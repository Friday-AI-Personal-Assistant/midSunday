export type DiagnosticSeverity = "info" | "warning" | "error" | "critical";

const REPORT_ID_PATTERN = /^MSR-([0-9A-Z]{1,13})-([0-9A-Z]{1,13})$/;
const MAX_BASE36_U64 = "3W5E11264SGSF";

function isCanonicalBase36U64(value: string): boolean {
  if (!value || value.length > 13 || (value.length > 1 && value.startsWith("0"))) return false;
  return value.length < 13 || value <= MAX_BASE36_U64;
}

/** Shared allowlist for canonical u64 Base36 diagnostic report identifiers. */
export function isValidDiagnosticReportId(value: unknown): value is string {
  if (typeof value !== "string") return false;
  const match = REPORT_ID_PATTERN.exec(value);
  return match !== null && match[0] === value
    && isCanonicalBase36U64(match[1]) && isCanonicalBase36U64(match[2]);
}

export type DiagnosticErrorDefinition = {
  code: string;
  category: string;
  title: string;
  severity: DiagnosticSeverity;
  userMessage: string;
  recovery: string;
};

/**
 * Stable codes identify a class of problem. They are not unique incident IDs.
 * Only codes wired to a real detection path should be shown to users.
 */
export const DIAGNOSTIC_ERROR_CATALOG: Readonly<Record<string, DiagnosticErrorDefinition>> = Object.freeze({
  "MS-NATIVE-001": {
    code: "MS-NATIVE-001",
    category: "native-runtime",
    title: "Native application failure",
    severity: "critical",
    userMessage: "A native application component stopped unexpectedly. A privacy-safe marker may be available in local diagnostic logs.",
    recovery: "Restart midSunday. If the issue repeats, review the local diagnostic log and share only the sanitized report. Preserve your database and model files.",
  },
  "MS-APP-001": {
    code: "MS-APP-001",
    category: "application",
    title: "Unexpected application error",
    severity: "error",
    userMessage: "An unexpected application operation failed. The app may still be usable.",
    recovery: "Dismiss this notice and retry the action once. If the problem repeats, share the error code and report ID with support. Do not include private conversation content.",
  },
  "MS-UI-001": {
    code: "MS-UI-001",
    category: "interface",
    title: "Interface rendering failure",
    severity: "error",
    userMessage: "The interface could not finish rendering. Reloading midSunday may restore the screen.",
    recovery: "Reload midSunday. If the issue returns, share the error code and report ID with support.",
  },
  "MS-ENGINE-001": {
    code: "MS-ENGINE-001",
    category: "local-engine",
    title: "Local AI engine unavailable",
    severity: "error",
    userMessage: "The local AI engine could not start or continue running.",
    recovery: "Check the selected server executable and engine status in Settings. Preserve your model and conversation data.",
  },
  "MS-MODEL-001": {
    code: "MS-MODEL-001",
    category: "model",
    title: "Model unavailable",
    severity: "warning",
    userMessage: "The selected local model could not be opened or verified.",
    recovery: "Check that the model file still exists and is readable, then run its verification again.",
  },
  "MS-STORAGE-001": {
    code: "MS-STORAGE-001",
    category: "storage",
    title: "Low local storage space",
    severity: "warning",
    userMessage: "A storage volume used by midSunday is running low on free space.",
    recovery: "Free space carefully or choose another suitable storage location. Do not delete application data or model files unless you know they are no longer needed.",
  },
  "MS-MEMORY-001": {
    code: "MS-MEMORY-001",
    category: "system-memory",
    title: "Low available system memory",
    severity: "warning",
    userMessage: "The operating system reports limited available memory. A large local model may not have enough headroom to start or run reliably.",
    recovery: "Close applications you are not using, then run the health check again. Model size and settings also affect memory needs; this warning does not mean the computer is unsupported.",
  },
  "MS-DB-001": {
    code: "MS-DB-001",
    category: "database",
    title: "Local database problem",
    severity: "critical",
    userMessage: "midSunday could not safely complete a local database operation.",
    recovery: "Do not delete the database. Check available disk space and permissions, and preserve a backup before attempting repair.",
  },
  "MS-VOICE-001": {
    code: "MS-VOICE-001",
    category: "voice",
    title: "Voice service unavailable",
    severity: "warning",
    userMessage: "A required voice component is unavailable.",
    recovery: "Check the selected speech model and voice settings. Text chat may remain available.",
  },
  "MS-AUDIO-001": {
    code: "MS-AUDIO-001",
    category: "audio-device",
    title: "Audio device unavailable",
    severity: "warning",
    userMessage: "midSunday could not access the selected microphone or speaker.",
    recovery: "Check the selected device, operating-system permissions, and whether another application is using it.",
  },
  "MS-NET-001": {
    code: "MS-NET-001",
    category: "optional-network",
    title: "Optional internet feature unavailable",
    severity: "info",
    userMessage: "An optional internet feature could not connect. Local features may continue to work.",
    recovery: "Check your connection and retry the optional feature. Local chat does not require this connection.",
  },
  "MS-PERM-001": {
    code: "MS-PERM-001",
    category: "permission",
    title: "Permission required",
    severity: "warning",
    userMessage: "midSunday does not have permission to complete this action.",
    recovery: "Review the relevant operating-system permission or selected-folder access, then retry.",
  },
  "MS-INSTALL-001": {
    code: "MS-INSTALL-001",
    category: "installation",
    title: "Required application component missing",
    severity: "critical",
    userMessage: "A required application component could not be found or loaded.",
    recovery: "Use the official installer or repair process. Do not download replacement DLL files from unofficial websites.",
  },
});

export type DiagnosticHealthCode =
  | "MS-DB-001"
  | "MS-ENGINE-001"
  | "MS-MODEL-001"
  | "MS-STORAGE-001"
  | "MS-MEMORY-001";

/** Maps concrete read-only health findings to their stable diagnostic categories. */
export function getDiagnosticHealthCode(findingId: string): DiagnosticHealthCode | null {
  const codes: Readonly<Record<string, DiagnosticHealthCode>> = {
    database: "MS-DB-001",
    runtime: "MS-ENGINE-001",
    server: "MS-ENGINE-001",
    model: "MS-MODEL-001",
    "model-registration": "MS-MODEL-001",
    "app-storage": "MS-STORAGE-001",
    "model-storage": "MS-STORAGE-001",
    memory: "MS-MEMORY-001",
  };
  return Object.prototype.hasOwnProperty.call(codes, findingId) ? codes[findingId] : null;
}

export function getDiagnosticErrorDefinition(code: string): DiagnosticErrorDefinition | null {
  return Object.prototype.hasOwnProperty.call(DIAGNOSTIC_ERROR_CATALOG, code) ? DIAGNOSTIC_ERROR_CATALOG[code] : null;
}

/** Generates non-secret correlation entropy, preferring the platform CSPRNG. */
function createDiagnosticIncidentEntropy(): string {
  try {
    const cryptoApi = globalThis.crypto;
    if (cryptoApi?.getRandomValues) {
      const bytes = cryptoApi.getRandomValues(new Uint8Array(5));
      let value = 0;
      for (const byte of bytes) value = value * 256 + byte;
      return value.toString(36).toUpperCase();
    }
  } catch { /* Fall back when Web Crypto is unavailable. */ }
  return Math.random().toString(36).slice(2, 10).toUpperCase() || "0";
}

/** Creates a local correlation ID; it is an identifier, not a secret or security token. */
export function createDiagnosticIncident(
  code: string,
  timestampMs: number,
  entropy?: string,
): { code: string; reportId: string } {
  if (!getDiagnosticErrorDefinition(code)) {
    throw new Error("Unknown diagnostic error code.");
  }
  if (!Number.isSafeInteger(timestampMs) || timestampMs < 0) {
    throw new Error("Diagnostic incident timestamp is invalid.");
  }
  // Base36 identifiers must use their canonical form: remove leading zeroes,
  // while retaining one zero when the supplied entropy contains only zeroes.
  if (entropy !== undefined && typeof entropy !== "string") {
    throw new Error("Diagnostic incident entropy is invalid.");
  }
  const sourceEntropy = entropy ?? createDiagnosticIncidentEntropy();
  const suffix = sourceEntropy.replace(/[^a-z0-9]/gi, "").slice(0, 8).toUpperCase().replace(/^0+(?=.)/, "");
  if (!suffix) {
    throw new Error("Diagnostic incident identifier requires a non-empty suffix.");
  }
  return { code, reportId: `MSR-${timestampMs.toString(36).toUpperCase()}-${suffix}` };
}


/** Returns a stable code only for a failure state produced by the runtime manager. */
export function getRuntimeDiagnosticCode(status: string): DiagnosticHealthCode | null {
  return status === "failed" ? getDiagnosticHealthCode("runtime") : null;
}

/** Builds a copyable summary from trusted catalogue text only; caller-supplied messages and paths are excluded. */
export function formatDiagnosticIncidentSummary(code: string, reportId: string): string | null {
  const definition = getDiagnosticErrorDefinition(code);
  if (!definition || !isValidDiagnosticReportId(reportId)) return null;
  return [
    "midSunday diagnostic incident",
    `Error code: ${definition.code}`,
    `Report ID: ${reportId}`,
    `Issue: ${definition.title}`,
    `Description: ${definition.userMessage}`,
    `Suggested action: ${definition.recovery}`,
  ].join("\n");
}


/** Maps only global uncaught failures to the safe application-level category. */
export function getAsyncApplicationDiagnosticCode(kind: string): string | null {
  return kind === "window-error" || kind === "unhandled-rejection" ? "MS-APP-001" : null;
}
