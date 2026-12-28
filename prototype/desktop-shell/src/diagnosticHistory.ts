import { getDiagnosticErrorDefinition, isValidDiagnosticReportId, type DiagnosticSeverity } from "./diagnosticErrors.ts";

export { isValidDiagnosticReportId } from "./diagnosticErrors.ts";

export type DiagnosticHistoryEntry = { code: string; reportId: string; occurredAtUnixMs: number };
export const DIAGNOSTIC_HISTORY_STORAGE_KEY = "midsunday-diagnostic-history-v1";
export const DIAGNOSTIC_HISTORY_CHANGED_EVENT = "midsunday-diagnostic-history-changed";
export const DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY = "midsunday-diagnostic-history-native-import-v1";
export const DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY = "midsunday-diagnostic-history-clear-revision-v1";
export const DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY = "midsunday-diagnostic-history-native-clear-before-v1";
export const DIAGNOSTIC_HISTORY_LIMIT = 50;
export const DIAGNOSTIC_HISTORY_RETENTION_MS = 30 * 24 * 60 * 60 * 1000;
const DIAGNOSTIC_HISTORY_MAX_RAW_LENGTH = 64 * 1024;
export const DIAGNOSTIC_HISTORY_MAX_SCANNED_ENTRIES = 500;
const MAX_NATIVE_MARKER_IMPORT_IDS = 4096;
const MAX_NATIVE_MARKER_IMPORT_RAW_LENGTH = 128 * 1024;
export const DIAGNOSTIC_HISTORY_MAX_FUTURE_SKEW_MS = 5 * 60 * 1000;

function isValidEntry(value: unknown, nowUnixMs: number): value is DiagnosticHistoryEntry {
  if (!value || typeof value !== "object") return false;
  const entry = value as Record<string, unknown>;
  return typeof entry.code === "string" && getDiagnosticErrorDefinition(entry.code) !== null
    && isValidDiagnosticReportId(entry.reportId)
    && Number.isSafeInteger(entry.occurredAtUnixMs)
    && (entry.occurredAtUnixMs as number) >= Math.max(0, nowUnixMs - DIAGNOSTIC_HISTORY_RETENTION_MS)
    && (entry.occurredAtUnixMs as number) <= nowUnixMs + DIAGNOSTIC_HISTORY_MAX_FUTURE_SKEW_MS;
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

function parseDiagnosticHistoryOrNull(raw: string | null, nowUnixMs: number): DiagnosticHistoryEntry[] | null {
  if (raw === null) return [];
  if (!raw || raw.length > DIAGNOSTIC_HISTORY_MAX_RAW_LENGTH) return null;
  try {
    const parsed: unknown = JSON.parse(raw);
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) return null;
    const envelope = parsed as { version?: unknown; entries?: unknown };
    if (envelope.version !== 1 || !Array.isArray(envelope.entries)) return null;
    return normalizeDiagnosticHistory(envelope.entries, nowUnixMs);
  } catch { return null; }
}

/** Shared canonical validator for the persisted native-marker clear timestamp. */
export function isValidDiagnosticHistoryNativeMarkerClearBefore(value: string): boolean {
  const match = /^(0|[1-9]\d{0,15})$/.exec(value);
  if (match === null || match[0] !== value) return false;
  const parsed = Number(match[0]);
  return Number.isSafeInteger(parsed) && parsed >= 0;
}

function parseNativeMarkerClearBeforeOrNull(raw: string | null): number | null {
  if (raw === null) return 0;
  return isValidDiagnosticHistoryNativeMarkerClearBefore(raw) ? Number(raw) : null;
}

/** Shared canonical validator for the persisted history-clear revision. */
export function isValidDiagnosticHistoryClearRevision(value: string): boolean {
  const match = /^(0|[1-9]\d{0,15})$/.exec(value);
  if (match === null || match[0] !== value) return false;
  const parsed = Number(match[0]);
  return Number.isSafeInteger(parsed) && parsed >= 0;
}

function parseDiagnosticHistoryClearRevisionOrNull(raw: string | null): number | null {
  if (raw === null) return 0;
  return isValidDiagnosticHistoryClearRevision(raw) ? Number(raw) : null;
}

function parseNativeDiagnosticMarkerImportIdsOrNull(raw: string | null): string[] | null {
  if (raw === null) return [];
  if (!raw || raw.length > MAX_NATIVE_MARKER_IMPORT_RAW_LENGTH) return null;
  try {
    const parsed: unknown = JSON.parse(raw);
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) return null;
    const envelope = parsed as { version?: unknown; ids?: unknown };
    if (envelope.version !== 1 || !Array.isArray(envelope.ids)
      || envelope.ids.length > MAX_NATIVE_MARKER_IMPORT_IDS
      || !envelope.ids.every((id) => isValidDiagnosticReportId(id))) return null;
    return Array.from(new Set(envelope.ids));
  } catch { return null; }
}

/** Keeps the legacy empty-list fallback for callers that only need display data. */
export function parseDiagnosticHistory(raw: string | null, nowUnixMs: number): DiagnosticHistoryEntry[] {
  return parseDiagnosticHistoryOrNull(raw, nowUnixMs) ?? [];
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

function readDiagnosticHistoryOrNull(): DiagnosticHistoryEntry[] | null {
  try {
    return parseDiagnosticHistoryOrNull(window.localStorage.getItem(DIAGNOSTIC_HISTORY_STORAGE_KEY), Date.now());
  } catch { return null; }
}

export function readDiagnosticHistoryState(): { entries: DiagnosticHistoryEntry[]; available: boolean } {
  let historyRaw: string | null;
  let ledgerRaw: string | null;
  let clearBeforeRaw: string | null;
  let clearRevisionRaw: string | null;
  try {
    const storage = window.localStorage;
    historyRaw = storage.getItem(DIAGNOSTIC_HISTORY_STORAGE_KEY);
    ledgerRaw = storage.getItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY);
    clearBeforeRaw = storage.getItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY);
    clearRevisionRaw = storage.getItem(DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY);
  } catch { return { entries: [], available: false }; }
  const entries = parseDiagnosticHistoryOrNull(historyRaw, Date.now());
  const ledger = parseNativeDiagnosticMarkerImportIdsOrNull(ledgerRaw);
  const clearBefore = parseNativeMarkerClearBeforeOrNull(clearBeforeRaw);
  const clearRevision = parseDiagnosticHistoryClearRevisionOrNull(clearRevisionRaw);
  const available = entries !== null && ledger !== null && clearBefore !== null && clearRevision !== null;
  return { entries: entries ?? [], available };
}

export function readDiagnosticHistory(): DiagnosticHistoryEntry[] {
  return readDiagnosticHistoryOrNull() ?? [];
}

/** Records a validated incident, optionally retaining its original event timestamp. */
export function recordDiagnosticHistoryIncident(
  incident: { code: string; reportId: string },
  occurredAtUnixMs: number = Date.now(),
): boolean {
  let now: number;
  let storage: Storage;
  let historyRaw: string | null;
  let ledgerRaw: string | null;
  let clearBeforeRaw: string | null;
  let clearRevisionRaw: string | null;
  try {
    now = Date.now();
    // Reject invalid incidents before even reading storage; never report a no-op
    // normalization as a successful persistence operation.
    if (!incident || typeof incident !== "object"
      || !isValidEntry({
        code: incident.code,
        reportId: incident.reportId,
        occurredAtUnixMs,
      }, now)) return false;
    storage = window.localStorage;
    historyRaw = storage.getItem(DIAGNOSTIC_HISTORY_STORAGE_KEY);
    ledgerRaw = storage.getItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY);
    clearBeforeRaw = storage.getItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY);
    clearRevisionRaw = storage.getItem(DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY);
  } catch { return false; }

  const current = parseDiagnosticHistoryOrNull(historyRaw, now);
  // All history writers share the same fail-closed rule: never mutate visible history
  // while any native-marker recovery metadata is unreadable.
  if (current === null
    || parseNativeDiagnosticMarkerImportIdsOrNull(ledgerRaw) === null
    || parseNativeMarkerClearBeforeOrNull(clearBeforeRaw) === null
    || parseDiagnosticHistoryClearRevisionOrNull(clearRevisionRaw) === null) return false;

  try {
    const next = appendDiagnosticHistoryEntry(current, incident, occurredAtUnixMs, now);
    storage.setItem(DIAGNOSTIC_HISTORY_STORAGE_KEY, serializeDiagnosticHistory(next, now));
  } catch { return false; }
  try { window.dispatchEvent(new Event(DIAGNOSTIC_HISTORY_CHANGED_EVENT)); }
  catch { /* The incident is persisted even if local event dispatch is unavailable. */ }
  return true;
}

/** Imports the bounded native-marker plan with one history write and one ledger write. */
export function importNativeDiagnosticMarkers(markers: unknown, nowUnixMs: number = Date.now()): boolean {
  if (!Number.isSafeInteger(nowUnixMs) || nowUnixMs < 0) return false;
  let storage: Storage;
  let previousHistory: string | null;
  let previousLedger: string | null;
  let clearBeforeRaw: string | null;
  let clearRevisionRaw: string | null;
  try {
    storage = window.localStorage;
    previousHistory = storage.getItem(DIAGNOSTIC_HISTORY_STORAGE_KEY);
    previousLedger = storage.getItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY);
    clearBeforeRaw = storage.getItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY);
    clearRevisionRaw = storage.getItem(DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY);
  } catch { return false; }

  const current = parseDiagnosticHistoryOrNull(previousHistory, nowUnixMs);
  // Do not replace history or recovery metadata when any stored value is unreadable.
  if (current === null
    || parseNativeDiagnosticMarkerImportIdsOrNull(previousLedger) === null
    || parseNativeMarkerClearBeforeOrNull(clearBeforeRaw) === null
    || parseDiagnosticHistoryClearRevisionOrNull(clearRevisionRaw) === null) return false;
  const clearBefore = parseNativeMarkerClearBeforeOrNull(clearBeforeRaw)!;
  const plan = prepareNativeDiagnosticMarkerImport(markers, previousLedger, nowUnixMs, clearBefore);
  const nextEntries = normalizeDiagnosticHistory([...current, ...plan.entries], nowUnixMs);
  const nextHistory = serializeDiagnosticHistory(nextEntries, nowUnixMs);
  const nextLedger = serializeNativeDiagnosticMarkerImportIds(plan.importedIds);

  try {
    storage.setItem(DIAGNOSTIC_HISTORY_STORAGE_KEY, nextHistory);
    storage.setItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, nextLedger);
  } catch {
    // localStorage has no multi-key transaction; restore both original values best-effort.
    for (const [key, value] of [
      [DIAGNOSTIC_HISTORY_STORAGE_KEY, previousHistory],
      [DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, previousLedger],
    ] as const) {
      try {
        if (value === null) storage.removeItem(key);
        else storage.setItem(key, value);
      } catch { /* A continuing storage failure can prevent rollback. */ }
    }
    return false;
  }

  if (plan.entries.length > 0) {
    try { window.dispatchEvent(new Event(DIAGNOSTIC_HISTORY_CHANGED_EVENT)); }
    catch { /* Persisted history remains valid if local notification is unavailable. */ }
  }
  return true;
}

export function clearDiagnosticHistory(): boolean {
  const keys = [
    DIAGNOSTIC_HISTORY_STORAGE_KEY,
    DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY,
    DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY,
    DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY,
  ];
  let storage: Storage;
  let previousValues: Map<string, string | null>;
  try {
    storage = window.localStorage;
    // Read the complete snapshot before making any changes. A failed read is a no-op.
    previousValues = new Map(keys.map((key) => [key, storage.getItem(key)]));
  } catch { return false; }

  const nowUnixMs = Date.now();
  const currentHistory = parseDiagnosticHistoryOrNull(
    previousValues.get(DIAGNOSTIC_HISTORY_STORAGE_KEY) ?? null, nowUnixMs,
  );
  const importedIds = parseNativeDiagnosticMarkerImportIdsOrNull(
    previousValues.get(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY) ?? null,
  );
  const clearBefore = parseNativeMarkerClearBeforeOrNull(
    previousValues.get(DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY) ?? null,
  );
  const currentRevision = parseDiagnosticHistoryClearRevisionOrNull(
    previousValues.get(DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY) ?? null,
  );
  // Clear is destructive: refuse it when any stored history or recovery metadata is unreadable.
  if (currentHistory === null || importedIds === null || clearBefore === null
    || currentRevision === null || currentRevision === Number.MAX_SAFE_INTEGER) return false;

  try {
    // Preserve native marker IDs already visible in history before deleting it.
    // If any later write fails, restore the previous values on a best-effort basis.
    const visibleNativeIds = currentHistory
      .filter((entry) => entry.code === "MS-NATIVE-001").map((entry) => entry.reportId);
    storage.setItem(
      DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY,
      serializeNativeDiagnosticMarkerImportIds([...importedIds, ...visibleNativeIds]),
    );
    // Suppress native markers that predate this clear, including markers not yet imported.
    storage.setItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, String(nowUnixMs));
    storage.setItem(DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, String(currentRevision + 1));
    storage.removeItem(DIAGNOSTIC_HISTORY_STORAGE_KEY);
  } catch {
    // localStorage has no multi-key transaction; restore the snapshot if a write fails.
    // A storage failure can also prevent rollback, so never claim that recovery succeeded.
    for (const [key, value] of previousValues) {
      try {
        if (value === null) storage.removeItem(key);
        else storage.setItem(key, value);
      } catch { /* Best effort: preserve every value the storage provider still accepts. */ }
    }
    return false;
  }

  try { window.dispatchEvent(new Event(DIAGNOSTIC_HISTORY_CHANGED_EVENT)); }
  catch { /* The persisted clear remains valid even if local event dispatch is unavailable. */ }
  return true;
}


/**
 * Builds a bounded import plan for native panic markers. The separate import
 * ledger survives Clear history, so retained native log entries are not
 * reintroduced after the user clears the visible incident list.
 */
export function prepareNativeDiagnosticMarkerImport(
  markers: unknown,
  importedRaw: string | null,
  nowUnixMs: number,
  clearBeforeUnixMs: number = 0,
): { entries: DiagnosticHistoryEntry[]; importedIds: string[] } {
  // This pure planner retains its compatibility fallback; persistence callers validate
  // the ledger strictly before allowing any write or destructive operation.
  const importedIds = parseNativeDiagnosticMarkerImportIdsOrNull(importedRaw) ?? [];
  if (!Array.isArray(markers) || !Number.isSafeInteger(nowUnixMs) || nowUnixMs < 0) {
    return { entries: [], importedIds };
  }

  const seen = new Set(importedIds);
  const entries: DiagnosticHistoryEntry[] = [];
  for (const marker of markers.slice(-MAX_NATIVE_MARKER_IMPORT_IDS)) {
    if (!marker || typeof marker !== "object") continue;
    const candidate = marker as Record<string, unknown>;
    if (candidate.code !== "MS-NATIVE-001"
      || !isValidDiagnosticReportId(candidate.reportId)
      || !Number.isSafeInteger(candidate.occurredAtUnixMs)
      || (candidate.occurredAtUnixMs as number) < Math.max(0, nowUnixMs - DIAGNOSTIC_HISTORY_RETENTION_MS)
      || (candidate.occurredAtUnixMs as number) > nowUnixMs + DIAGNOSTIC_HISTORY_MAX_FUTURE_SKEW_MS
      || (Number.isSafeInteger(clearBeforeUnixMs) && clearBeforeUnixMs > 0
        && (candidate.occurredAtUnixMs as number) <= clearBeforeUnixMs)) continue;
    if (!seen.has(candidate.reportId)) {
      seen.add(candidate.reportId);
      entries.push({
        code: "MS-NATIVE-001",
        reportId: candidate.reportId,
        occurredAtUnixMs: candidate.occurredAtUnixMs as number,
      });
    }
  }
  return {
    entries: normalizeDiagnosticHistory(entries, nowUnixMs),
    importedIds: Array.from(seen).slice(-MAX_NATIVE_MARKER_IMPORT_IDS),
  };
}

export function serializeNativeDiagnosticMarkerImportIds(ids: readonly string[]): string {
  const valid = ids.filter((id) => isValidDiagnosticReportId(id));
  return JSON.stringify({ version: 1, ids: Array.from(new Set(valid)).slice(-MAX_NATIVE_MARKER_IMPORT_IDS) });
}

/** Returns the local clear revision used to invalidate an in-flight marker import. */
export function getDiagnosticHistoryClearRevision(): string | null {
  try {
    // An absent key is the initial, never-cleared state; storage access failure stays unavailable.
    return window.localStorage.getItem(DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY) ?? "0";
  } catch { return null; }
}

/** Returns the timestamp before which native markers stay suppressed after Clear history. */
export function getDiagnosticHistoryNativeMarkerClearBefore(): number | null {
  try {
    return parseNativeMarkerClearBeforeOrNull(
      window.localStorage.getItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY),
    );
  } catch { return null; }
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
