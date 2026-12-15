import { getDiagnosticErrorDefinition, type DiagnosticSeverity } from "./diagnosticErrors.ts";

export type DiagnosticHistoryEntry = { code: string; reportId: string; occurredAtUnixMs: number };
export const DIAGNOSTIC_HISTORY_STORAGE_KEY = "midsunday-diagnostic-history-v1";
export const DIAGNOSTIC_HISTORY_CHANGED_EVENT = "midsunday-diagnostic-history-changed";
export const DIAGNOSTIC_HISTORY_LIMIT = 50;
export const DIAGNOSTIC_HISTORY_RETENTION_MS = 30 * 24 * 60 * 60 * 1000;
const DIAGNOSTIC_HISTORY_MAX_RAW_LENGTH = 64 * 1024;
export const DIAGNOSTIC_HISTORY_MAX_SCANNED_ENTRIES = 500;
const REPORT_ID_PATTERN = /^MSR-[0-9A-Z]+-[A-Z0-9]{1,8}$/;

function isValidEntry(value: unknown, nowUnixMs: number): value is DiagnosticHistoryEntry {
  if (!value || typeof value !== "object") return false;
  const entry = value as Record<string, unknown>;
  return typeof entry.code === "string" && getDiagnosticErrorDefinition(entry.code) !== null
    && typeof entry.reportId === "string" && REPORT_ID_PATTERN.test(entry.reportId)
    && Number.isSafeInteger(entry.occurredAtUnixMs)
    && (entry.occurredAtUnixMs as number) >= Math.max(0, nowUnixMs - DIAGNOSTIC_HISTORY_RETENTION_MS)
    && (entry.occurredAtUnixMs as number) <= nowUnixMs + 5 * 60 * 1000;
}

/** Keeps only known codes and identifier/time metadata; all free-form text is discarded. */
export function normalizeDiagnosticHistory(value: unknown, nowUnixMs: number): DiagnosticHistoryEntry[] {
  if (!Array.isArray(value) || !Number.isSafeInteger(nowUnixMs) || nowUnixMs < 0) return [];
  const seen = new Set<string>();
  const entries: DiagnosticHistoryEntry[] = [];
  // History is normally at most 50 entries; cap untrusted/corrupted input work as well.
  for (const item of value.slice(0, DIAGNOSTIC_HISTORY_MAX_SCANNED_ENTRIES)) {
    if (!isValidEntry(item, nowUnixMs) || seen.has(item.reportId)) continue;
    seen.add(item.reportId);
    entries.push({ code: item.code, reportId: item.reportId, occurredAtUnixMs: item.occurredAtUnixMs });
  }
  return entries.sort((a, b) => b.occurredAtUnixMs - a.occurredAtUnixMs).slice(0, DIAGNOSTIC_HISTORY_LIMIT);
}

export function parseDiagnosticHistory(raw: string | null, nowUnixMs: number): DiagnosticHistoryEntry[] {
  if (!raw || raw.length > DIAGNOSTIC_HISTORY_MAX_RAW_LENGTH) return [];
  try {
    const parsed: unknown = JSON.parse(raw);
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) return [];
    const envelope = parsed as { version?: unknown; entries?: unknown };
    return envelope.version === 1 ? normalizeDiagnosticHistory(envelope.entries, nowUnixMs) : [];
  } catch { return []; }
}

/** Normalizes against the current time while preserving the incident's original occurrence time. */
export function appendDiagnosticHistoryEntry(
  current: unknown,
  incident: { code: string; reportId: string },
  occurredAtUnixMs: number,
  nowUnixMs: number = occurredAtUnixMs,
): DiagnosticHistoryEntry[] {
  // Reserve one scan slot so a new incident is never discarded behind oversized prior input.
  const previousEntries = Array.isArray(current)
    ? current.slice(0, DIAGNOSTIC_HISTORY_MAX_SCANNED_ENTRIES - 1)
    : [];
  return normalizeDiagnosticHistory([...previousEntries, {
    code: incident.code, reportId: incident.reportId, occurredAtUnixMs,
  }], nowUnixMs);
}

export function serializeDiagnosticHistory(entries: unknown, nowUnixMs: number): string {
  return JSON.stringify({ version: 1, entries: normalizeDiagnosticHistory(entries, nowUnixMs) });
}

export function readDiagnosticHistory(): DiagnosticHistoryEntry[] {
  try { return parseDiagnosticHistory(window.localStorage.getItem(DIAGNOSTIC_HISTORY_STORAGE_KEY), Date.now()); }
  catch { return []; }
}

/** Records a validated incident, optionally retaining its original event timestamp. */
export function recordDiagnosticHistoryIncident(
  incident: { code: string; reportId: string },
  occurredAtUnixMs: number = Date.now(),
): boolean {
  try {
    const now = Date.now();
    const next = appendDiagnosticHistoryEntry(readDiagnosticHistory(), incident, occurredAtUnixMs, now);
    window.localStorage.setItem(DIAGNOSTIC_HISTORY_STORAGE_KEY, serializeDiagnosticHistory(next, now));
    window.dispatchEvent(new Event(DIAGNOSTIC_HISTORY_CHANGED_EVENT));
    return true;
  } catch { return false; }
}

export function clearDiagnosticHistory(): boolean {
  try {
    window.localStorage.removeItem(DIAGNOSTIC_HISTORY_STORAGE_KEY);
    window.dispatchEvent(new Event(DIAGNOSTIC_HISTORY_CHANGED_EVENT));
    return true;
  } catch { return false; }
}


/** Filters the bounded incident list using only trusted catalogue metadata and stable identifiers. */
export function filterDiagnosticHistoryEntries(
  entries: readonly DiagnosticHistoryEntry[],
  query: string,
  severity: "all" | DiagnosticSeverity = "all",
): DiagnosticHistoryEntry[] {
  const needle = query.trim().toLowerCase();
  return entries.filter((entry) => {
    const definition = getDiagnosticErrorDefinition(entry.code);
    if (!definition || (severity !== "all" && definition.severity !== severity)) return false;
    if (!needle) return true;
    return [definition.title, entry.code, entry.reportId]
      .some((value) => value.toLowerCase().includes(needle));
  });
}


/** Resolves incident explanation and recovery steps exclusively from the trusted catalogue. */
export function getDiagnosticIncidentDetails(code: string) {
  const definition = getDiagnosticErrorDefinition(code);
  if (!definition) return null;
  return {
    title: definition.title,
    category: definition.category,
    severity: definition.severity,
    description: definition.userMessage,
    recovery: definition.recovery,
  };
}
