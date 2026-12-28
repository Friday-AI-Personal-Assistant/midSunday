import {
  getDiagnosticHealthCode,
  getRuntimeDiagnosticCode,
  type DiagnosticHealthCode,
} from "./diagnosticErrors.ts";

export type StartupDiagnosticsSnapshot = {
  database: { status: string; detail: string };
  runtimeStatus: string;
  modelRegistration: string;
  serverExecutable: { status: string; detail: string };
  modelFile: { status: string; detail: string };
  appDataVolume: { status: string; detail: string };
  modelVolume: { status: string; detail: string };
  memory: { status: string; detail: string };
};

/** Maps only known, privacy-safe manual-check failures to user-facing guidance. */
export function getManualDiagnosticsErrorMessage(error: unknown): string {
  const message = error instanceof Error ? error.message : typeof error === "string" ? error : "";
  if (message === "A local diagnostic check is already running.") {
    return "A previous local diagnostic check is still running in the background. Wait for it to finish before trying again.";
  }
  if (message === "Diagnostic operation timed out.") {
    return "The local diagnostic check is taking longer than expected. The background check may still finish; you can retry.";
  }
  return "The local diagnostic check could not complete. Check that the app is running correctly and try again.";
}

/** Maps startup-check failures to safe, actionable text without exposing native details. */
export function getStartupDiagnosticsErrorMessage(error: unknown): string {
  const message = error instanceof Error ? error.message : typeof error === "string" ? error : "";
  if (message === "A local diagnostic check is already running.") {
    return "Another local health check is already running. Startup will continue normally; try the startup check again shortly.";
  }
  if (message === "Diagnostic operation timed out.") {
    return "The startup health check is taking longer than expected. The background check may still finish; you can retry.";
  }
  return "The startup health check could not complete. Startup will continue normally; open Settings → Diagnostics to run a full check.";
}

export type StartupDiagnosticFinding = {
  id: string;
  title: string;
  message: string;
  code: DiagnosticHealthCode;
};

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

/** Accept only statuses emitted by the corresponding native diagnostic check. */
function readCheck(
  value: unknown,
  allowedStatuses: readonly string[],
): { status: string } | null {
  if (!isRecord(value) || typeof value.status !== "string" || !allowedStatuses.includes(value.status)) {
    return null;
  }
  return { status: value.status };
}

/**
 * Build visible text from frontend-owned messages, never from native detail strings.
 * This keeps paths, OS error text, and future diagnostic payloads out of startup notices.
 */
function getSafeFindingMessage(id: string, status: string): string {
  const messages: Readonly<Record<string, Readonly<Record<string, string>>>> = {
    database: {
      warning: "The local conversation database needs attention. Open Settings → Diagnostics to run a full check.",
      unavailable: "The local conversation database could not be checked. Open Settings → Diagnostics to investigate.",
    },
    server: {
      invalid_path: "The configured local server path is invalid. Review the server selection in Settings.",
      missing: "The selected local server file could not be found. Check its location in Settings.",
      unavailable: "The selected local server file could not be inspected. Check file access and permissions.",
      not_a_file: "The selected server path is not a regular file. Choose the llama-server executable.",
      wrong_file_type: "The selected server file has the wrong type. On Windows, choose llama-server.exe.",
      not_executable: "The selected server file does not have executable permission. Review its file permissions.",
    },
    model: {
      invalid_path: "The configured model path is invalid. Review the model selection in Settings.",
      missing: "The selected GGUF model file could not be found. Check its location in Settings.",
      unavailable: "The selected model file could not be inspected. Check file access and permissions.",
      not_a_file: "The selected model path is not a regular file. Choose a GGUF model file.",
      wrong_file_type: "The selected model file does not use the required .gguf file type.",
      empty: "The selected GGUF file does not contain model data.",
      invalid_gguf: "The selected file does not contain a valid GGUF header.",
    },
    "model-registration": {
      unregistered: "The selected GGUF is usable, but it is not registered in the local model library. Register it in Model Manager to track its saved fingerprint.",
      unavailable: "The local model library could not confirm whether the selected GGUF is registered. Check Model Manager; startup does not hash the model file.",
    },
    "app-storage": {
      low: "The app-data storage volume is running low on free space.",
      critical: "The app-data storage volume has critically low free space.",
    },
    "model-storage": {
      low: "The model storage volume is running low on free space.",
      critical: "The model storage volume has critically low free space.",
    },
    memory: {
      low: "Available system memory is limited. Close applications you are not using and run a manual check.",
      critical: "Available system memory is critically low. Close applications you are not using and run a manual check.",
    },
  };
  return messages[id]?.[status] ?? "A local health check reported an issue. Open Settings → Diagnostics for more information.";
}

/** Converts only recognised native states into actionable startup findings. */
export function getStartupDiagnosticFindings(value: unknown): StartupDiagnosticFinding[] {
  if (!isRecord(value)) return [];
  const database = readCheck(value.database, ["healthy", "warning", "unavailable"]);
  const server = readCheck(value.serverExecutable, [
    "ready", "not_configured", "invalid_path", "missing", "unavailable",
    "not_a_file", "wrong_file_type", "not_executable",
  ]);
  const model = readCheck(value.modelFile, [
    "ready", "not_configured", "invalid_path", "missing", "unavailable",
    "not_a_file", "wrong_file_type", "empty", "invalid_gguf",
  ]);
  const modelRegistration = readCheck(
    { status: value.modelRegistration },
    ["registered", "unregistered", "not_configured", "unavailable"],
  );
  const storageStatuses = ["healthy", "low", "critical", "unavailable", "not_configured"] as const;
  const appStorage = readCheck(value.appDataVolume, storageStatuses);
  const modelStorage = readCheck(value.modelVolume, storageStatuses);
  const memory = readCheck(value.memory, ["healthy", "low", "critical", "unavailable"]);
  const findings: StartupDiagnosticFinding[] = [];

  const addFinding = (id: string, title: string, check: { status: string } | null) => {
    const code = getDiagnosticHealthCode(id);
    if (check && code) findings.push({ id, title, message: getSafeFindingMessage(id, check.status), code });
  };

  if (database && database.status !== "healthy") {
    addFinding("database", "Conversation database", database);
  }
  const runtimeCode = getRuntimeDiagnosticCode(
    typeof value.runtimeStatus === "string" ? value.runtimeStatus : "",
  );
  if (runtimeCode) {
    findings.push({
      id: "runtime",
      title: "Local AI engine",
      message: "The managed local AI engine reported a failure. Check its status in Settings before trying again.",
      code: runtimeCode,
    });
  }
  if (server && server.status !== "ready" && server.status !== "not_configured") {
    addFinding("server", "Local server executable", server);
  }
  if (model && model.status !== "ready" && model.status !== "not_configured") {
    addFinding("model", "Configured GGUF model", model);
  }
  if (modelRegistration && (
    modelRegistration.status === "unregistered"
    || (modelRegistration.status === "unavailable" && model?.status === "ready")
  )) {
    addFinding("model-registration", "Model library registration", modelRegistration);
  }
  if (memory && (memory.status === "critical" || memory.status === "low")) {
    addFinding("memory", "Available system memory", memory);
  }
  if (appStorage && (appStorage.status === "critical" || appStorage.status === "low")) {
    addFinding("app-storage", "App-data storage", appStorage);
  }
  if (modelStorage && (modelStorage.status === "critical" || modelStorage.status === "low")) {
    addFinding("model-storage", "Model storage", modelStorage);
  }
  return findings;
}


/**
 * Prevents late startup-check responses from reopening a dismissed notice or
 * overwriting a newer retry. Invalidation is also used when the component unmounts.
 */
export class StartupDiagnosticRequestGate {
  private generation = 0;
  private dismissed = false;

  begin(): number {
    this.generation += 1;
    return this.generation;
  }

  isCurrent(requestId: number): boolean {
    return !this.dismissed && requestId === this.generation;
  }

  invalidate(): void {
    this.generation += 1;
  }

  dismiss(): void {
    this.dismissed = true;
    this.invalidate();
  }
}


/**
 * Bounds how long the startup notice waits for a native health snapshot.
 * Timing out does not cancel the native operation; it only releases the UI.
 */
export async function withDiagnosticTimeout<T>(
  operation: Promise<T>,
  timeoutMs: number,
): Promise<T> {
  if (!Number.isFinite(timeoutMs) || timeoutMs <= 0) {
    throw new RangeError("Diagnostic timeout must be a positive finite duration.");
  }
  let timeout: ReturnType<typeof setTimeout> | undefined;
  try {
    return await Promise.race([
      operation,
      new Promise<never>((_, reject) => {
        timeout = setTimeout(() => reject(new Error("Diagnostic operation timed out.")), timeoutMs);
      }),
    ]);
  } finally {
    if (timeout !== undefined) clearTimeout(timeout);
  }
}

/** Backwards-compatible name for the startup notice's shared timeout helper. */
export const withStartupDiagnosticTimeout = withDiagnosticTimeout;
