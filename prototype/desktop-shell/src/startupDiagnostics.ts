export type StartupDiagnosticsSnapshot = {
  database: { status: string; detail: string };
  runtimeStatus: string;
  serverExecutable: { status: string; detail: string };
  modelFile: { status: string; detail: string };
  appDataVolume: { status: string; detail: string };
  modelVolume: { status: string; detail: string };
  memory: { status: string; detail: string };
};

export type StartupDiagnosticFinding = {
  id: string;
  title: string;
  message: string;
  code: "MS-DB-001" | "MS-ENGINE-001" | "MS-MODEL-001" | "MS-STORAGE-001" | "MS-MEMORY-001";
};

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

function readCheck(value: unknown): { status: string; detail: string } | null {
  if (!isRecord(value) || typeof value.status !== "string") return null;
  return {
    status: value.status.slice(0, 40),
    detail: typeof value.detail === "string" ? value.detail.slice(0, 240) : "No additional detail is available.",
  };
}

/** Converts only recognised startup states into actionable, privacy-safe findings. */
export function getStartupDiagnosticFindings(value: unknown): StartupDiagnosticFinding[] {
  if (!isRecord(value)) return [];
  const database = readCheck(value.database);
  const server = readCheck(value.serverExecutable);
  const model = readCheck(value.modelFile);
  const appStorage = readCheck(value.appDataVolume);
  const modelStorage = readCheck(value.modelVolume);
  const memory = readCheck(value.memory);
  const findings: StartupDiagnosticFinding[] = [];

  if (database && database.status !== "healthy") {
    findings.push({ id: "database", title: "Conversation database", message: database.detail, code: "MS-DB-001" });
  }
  if (value.runtimeStatus === "failed") {
    findings.push({ id: "runtime", title: "Local AI engine", message: "The managed local AI engine reported a failure. Check its status in Settings before trying again.", code: "MS-ENGINE-001" });
  }
  if (server && server.status !== "ready" && server.status !== "not_configured") {
    findings.push({ id: "server", title: "Local server executable", message: server.detail, code: "MS-ENGINE-001" });
  }
  if (model && model.status !== "ready" && model.status !== "not_configured") {
    findings.push({ id: "model", title: "Configured GGUF model", message: model.detail, code: "MS-MODEL-001" });
  }
  if (memory && (memory.status === "critical" || memory.status === "low")) {
    findings.push({ id: "memory", title: "Available system memory", message: memory.detail, code: "MS-MEMORY-001" });
  }
  for (const [id, title, volume] of [
    ["app-storage", "App-data storage", appStorage],
    ["model-storage", "Model storage", modelStorage],
  ] as const) {
    if (volume && (volume.status === "critical" || volume.status === "low")) {
      findings.push({ id, title, message: volume.detail, code: "MS-STORAGE-001" });
    }
  }
  return findings;
}
