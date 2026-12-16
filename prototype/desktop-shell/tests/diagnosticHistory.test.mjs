import test from "node:test";
import assert from "node:assert/strict";
import {
  appendDiagnosticHistoryEntry, clearDiagnosticHistory, importNativeDiagnosticMarkers, DIAGNOSTIC_HISTORY_LIMIT, DIAGNOSTIC_HISTORY_RETENTION_MS,
  DIAGNOSTIC_HISTORY_MAX_SCANNED_ENTRIES, DIAGNOSTIC_HISTORY_STORAGE_KEY,
  DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY,
  DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, getDiagnosticHistoryClearRevision, isValidDiagnosticHistoryClearRevision,
  isValidDiagnosticHistoryNativeMarkerClearBefore, isValidDiagnosticReportId, prepareNativeDiagnosticMarkerImport, recordDiagnosticHistoryIncident, serializeNativeDiagnosticMarkerImportIds,
  filterDiagnosticHistoryEntries, getDiagnosticHistoryNativeMarkerClearBefore, getDiagnosticIncidentDetails, normalizeDiagnosticHistory, parseDiagnosticHistory, readDiagnosticHistoryState, serializeDiagnosticHistory,
} from "../src/diagnosticHistory.ts";

const now = 1_797_000_000_000;
const incident = (n) => ({ code: "MS-DB-001", reportId: "MSR-" + n.toString(36).toUpperCase() + "-ABC123" });

test("diagnostic report IDs share one allowlisted validation contract", () => {
  for (const id of [
    "MSR-ABC123-1",
    "MSR-0-ABC123",
    "MSR-ABC123-123456789ABCD",
    "MSR-3W5E11264SGSF-3W5E11264SGSF",
  ]) {
    assert.equal(isValidDiagnosticReportId(id), true);
  }
  for (const id of [
    "", "MSR--1", "MSR-ABC123-", "MSR-ABC123-123456789ABCDE", "MSR-ABC123-private!",
    "MSR-00-1", "MSR-ABC123-01", "MSR-3W5E11264SGSG-1", "MSR-1-3W5E11264SGSG",
    "MSR-12345678901234-1", "MSR-ABC123-1\n", "MSR-ABC123-1\r",
    "MSR-ABC123-1\u2028", "MSR-ABC123-1\u2029",
  ]) {
    assert.equal(isValidDiagnosticReportId(id), false);
  }
});

test("native marker clear timestamps require canonical safe-integer decimal strings", () => {
  for (const timestamp of ["0", "1", "1800000000000", "9007199254740991"]) {
    assert.equal(isValidDiagnosticHistoryNativeMarkerClearBefore(timestamp), true);
  }
  for (const timestamp of ["", "00", "01", "-1", "1.0", "9007199254740992", "12345678901234567", "1\n", "1\r", "1\u2028", "1\u2029"]) {
    assert.equal(isValidDiagnosticHistoryNativeMarkerClearBefore(timestamp), false);
  }
});

test("history-clear revisions share one canonical safe-integer validation contract", () => {
  for (const revision of ["0", "1", "9007199254740991"]) {
    assert.equal(isValidDiagnosticHistoryClearRevision(revision), true);
  }
  for (const revision of ["", "01", "-1", "1.0", "9007199254740992", "12345678901234567"]) {
    assert.equal(isValidDiagnosticHistoryClearRevision(revision), false);
  }
});

test("missing history-clear revision is the initial zero revision, but storage failure is unavailable", () => {
  const previousWindow = globalThis.window;
  try {
    globalThis.window = { localStorage: { getItem() { return null; } } };
    assert.equal(getDiagnosticHistoryClearRevision(), "0");
    globalThis.window = { get localStorage() { throw new Error("blocked"); } };
    assert.equal(getDiagnosticHistoryClearRevision(), null);
  } finally {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  }
});

test("history stores only allowlisted incident metadata and sorts newest first", () => {
  const entries = appendDiagnosticHistoryEntry([], incident(1), now - 1000);
  const next = appendDiagnosticHistoryEntry(entries, incident(2), now);
  assert.deepEqual(next.map((item) => item.reportId), [incident(2).reportId, incident(1).reportId]);
  assert.deepEqual(Object.keys(next[0]).sort(), ["code", "occurredAtUnixMs", "reportId"]);
});

test("history rejects unknown codes, malformed IDs, future dates, and expired entries", () => {
  const entries = normalizeDiagnosticHistory([
    { ...incident(1), occurredAtUnixMs: now },
    { code: "MS-UNKNOWN-001", reportId: incident(2).reportId, occurredAtUnixMs: now },
    { code: "toString", reportId: "MSR-ABC123-PROTOTYPE", occurredAtUnixMs: now },
    { code: "constructor", reportId: "MSR-ABC123-CONSTRUCTOR", occurredAtUnixMs: now },
    { code: "MS-DB-001", reportId: "not-a-report", occurredAtUnixMs: now },
    { ...incident(3), occurredAtUnixMs: now + 10 * 60 * 1000 },
    { ...incident(4), occurredAtUnixMs: now - DIAGNOSTIC_HISTORY_RETENTION_MS - 1 },
  ], now);
  assert.deepEqual(entries.map((item) => item.reportId), [incident(1).reportId]);
});

test("history deduplicates report IDs and enforces the bounded entry limit", () => {
  const many = Array.from({ length: DIAGNOSTIC_HISTORY_LIMIT + 5 }, (_, i) => ({ ...incident(i + 1), occurredAtUnixMs: now - i }));
  const normalized = normalizeDiagnosticHistory([...many, many[0]], now);
  assert.equal(normalized.length, DIAGNOSTIC_HISTORY_LIMIT);
  assert.equal(new Set(normalized.map((item) => item.reportId)).size, normalized.length);
});

test("history accepts process-scoped native IDs and legacy short IDs", () => {
  const entries = normalizeDiagnosticHistory([
    { code: "MS-NATIVE-001", reportId: "MSR-ABC123-123456789ABCD", occurredAtUnixMs: now },
    { code: "MS-NATIVE-001", reportId: "MSR-ABC123-1", occurredAtUnixMs: now - 1 },
  ], now);
  assert.equal(entries.length, 2);
  assert.equal(entries[0].reportId, "MSR-ABC123-123456789ABCD");
  assert.equal(entries[1].reportId, "MSR-ABC123-1");
});

test("history parser safely handles invalid JSON and unsupported versions", () => {
  assert.deepEqual(parseDiagnosticHistory("{broken", now), []);
  assert.deepEqual(parseDiagnosticHistory(JSON.stringify({ version: 2, entries: [incident(1)] }), now), []);
});

test("history parser distinguishes an empty store from malformed or unsupported stored data", () => {
  assert.deepEqual(parseDiagnosticHistory(null, now), []);
  assert.deepEqual(parseDiagnosticHistory("{broken", now), []);
  assert.deepEqual(parseDiagnosticHistory(JSON.stringify({ version: 2, entries: [] }), now), []);
});

test("incident recording preserves malformed or unsupported stored history", () => {
  for (const raw of ["{broken", JSON.stringify({ version: 2, entries: [] }), " ".repeat(64 * 1024 + 1)]) {
    const values = new Map([[DIAGNOSTIC_HISTORY_STORAGE_KEY, raw]]);
    const previousWindow = globalThis.window;
    let writes = 0;
    globalThis.window = {
      localStorage: {
        getItem(key) { return values.get(key) ?? null; },
        setItem(key, value) { writes += 1; values.set(key, String(value)); },
      },
      dispatchEvent() { return true; },
    };
    try {
      assert.equal(recordDiagnosticHistoryIncident(incident(33), now), false);
      assert.equal(writes, 0);
      assert.equal(values.get(DIAGNOSTIC_HISTORY_STORAGE_KEY), raw);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("native marker import refuses to replace an unreadable import ledger", () => {
  for (const raw of ["{broken", JSON.stringify({ version: 2, ids: [] }), JSON.stringify({ version: 1, ids: ["invalid"] }), " ".repeat(128 * 1024 + 1)]) {
    const values = new Map([[DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, raw]]);
    const previousWindow = globalThis.window;
    let writes = 0;
    globalThis.window = {
      localStorage: {
        getItem(key) { return values.get(key) ?? null; },
        setItem(key, value) { writes += 1; values.set(key, String(value)); },
        removeItem(key) { writes += 1; values.delete(key); },
      },
      dispatchEvent() { return true; },
    };
    try {
      assert.equal(importNativeDiagnosticMarkers([{
        code: "MS-NATIVE-001", reportId: "MSR-ABC123-LEDGER", occurredAtUnixMs: now,
      }], now), false);
      assert.equal(writes, 0);
      assert.equal(values.get(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY), raw);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("native marker import preserves malformed or unsupported stored history", () => {
  for (const raw of ["{broken", JSON.stringify({ version: 2, entries: [] })]) {
    const values = new Map([[DIAGNOSTIC_HISTORY_STORAGE_KEY, raw]]);
    const previousWindow = globalThis.window;
    let writes = 0;
    globalThis.window = {
      localStorage: {
        getItem(key) { return values.get(key) ?? null; },
        setItem(key, value) { writes += 1; values.set(key, String(value)); },
        removeItem(key) { values.delete(key); },
      },
      dispatchEvent() { return true; },
    };
    try {
      assert.equal(importNativeDiagnosticMarkers([{
        code: "MS-NATIVE-001", reportId: "MSR-ABC123-IMPORT", occurredAtUnixMs: now,
      }], now), false);
      assert.equal(writes, 0);
      assert.equal(values.get(DIAGNOSTIC_HISTORY_STORAGE_KEY), raw);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("history parser rejects oversized serialized input before JSON parsing", () => {
  const oversized = " ".repeat(64 * 1024 + 1);
  assert.deepEqual(parseDiagnosticHistory(oversized, now), []);
});

test("history normalization scans only a bounded number of untrusted entries", () => {
  const many = Array.from({ length: 700 }, (_, i) => ({
    ...incident(i + 1),
    occurredAtUnixMs: now - i,
  }));
  const normalized = normalizeDiagnosticHistory(many, now);
  assert.equal(normalized.length, DIAGNOSTIC_HISTORY_LIMIT);
  assert.equal(normalized[0].reportId, incident(1).reportId);
  assert.equal(normalized.at(-1).reportId, incident(DIAGNOSTIC_HISTORY_LIMIT).reportId);
});


test("history append bounds prior input while always including the new incident", () => {
  const many = Array.from({ length: 700 }, (_, i) => ({
    ...incident(i + 1),
    occurredAtUnixMs: now - i,
  }));
  let inspectedSourceEntries = 0;
  const oversized = new Proxy(many, {
    get(target, property, receiver) {
      if (typeof property === "string" && /^\d+$/.test(property)) inspectedSourceEntries += 1;
      return Reflect.get(target, property, receiver);
    },
  });
  const added = appendDiagnosticHistoryEntry(oversized, incident(1001), now + 1, now);
  assert.equal(inspectedSourceEntries, DIAGNOSTIC_HISTORY_MAX_SCANNED_ENTRIES - 1);
  assert.equal(added[0].reportId, incident(1001).reportId);
  assert.equal(added.some((entry) => entry.reportId === incident(500).reportId), false);
});

test("native panic marker imports are deduplicated by a separate bounded ledger", () => {
  const marker = { code: "MS-NATIVE-001", reportId: "MSR-ABC123-A", occurredAtUnixMs: now };
  const first = prepareNativeDiagnosticMarkerImport([marker], null, now);
  assert.deepEqual(first.entries, [marker]);
  const stored = serializeNativeDiagnosticMarkerImportIds(first.importedIds);
  const second = prepareNativeDiagnosticMarkerImport([marker], stored, now);
  assert.deepEqual(second.entries, []);
  assert.deepEqual(second.importedIds, [marker.reportId]);
});

test("native marker import rejects malformed, stale, future, and unrelated records", () => {
  const valid = { code: "MS-NATIVE-001", reportId: "MSR-ABC123-B", occurredAtUnixMs: now };
  const plan = prepareNativeDiagnosticMarkerImport([
    valid,
    { ...valid, reportId: "invalid" },
    { ...valid, code: "MS-APP-001", reportId: "MSR-ABC123-C" },
    { ...valid, reportId: "MSR-ABC123-D", occurredAtUnixMs: now - DIAGNOSTIC_HISTORY_RETENTION_MS - 1 },
    { ...valid, reportId: "MSR-ABC123-E", occurredAtUnixMs: now + 10 * 60 * 1000 },
  ], null, now);
  assert.deepEqual(plan.entries, [valid]);
  assert.deepEqual(plan.importedIds, [valid.reportId]);
});

test("native markers predating Clear history stay suppressed even if never imported", () => {
  const oldMarker = { code: "MS-NATIVE-001", reportId: "MSR-ABC123-G", occurredAtUnixMs: now - 1 };
  const newMarker = { code: "MS-NATIVE-001", reportId: "MSR-ABC123-H", occurredAtUnixMs: now + 1 };
  const plan = prepareNativeDiagnosticMarkerImport([oldMarker, newMarker], null, now + 2, now);
  assert.deepEqual(plan.entries, [newMarker]);
  assert.deepEqual(plan.importedIds, [newMarker.reportId]);
});

test("native markers created later in the same second as Clear history remain visible", () => {
  const clearCutoff = now + 100;
  const markerCreatedAfterClear = {
    code: "MS-NATIVE-001",
    reportId: "MSR-ABC123-J",
    occurredAtUnixMs: now + 250,
  };
  const plan = prepareNativeDiagnosticMarkerImport(
    [markerCreatedAfterClear], null, now + 300, clearCutoff,
  );
  assert.deepEqual(plan.entries, [markerCreatedAfterClear]);
});

test("native marker clear cutoff does not suppress markers that occur afterwards", () => {
  const marker = { code: "MS-NATIVE-001", reportId: "MSR-ABC123-I", occurredAtUnixMs: now + 1000 };
  const plan = prepareNativeDiagnosticMarkerImport([marker], null, now + 1000, now);
  assert.deepEqual(plan.entries, [marker]);
});

test("native marker import ledger remains bounded and excludes invalid IDs", () => {
  const ids = Array.from({ length: 4200 }, (_, index) => "MSR-" + index.toString(36).toUpperCase() + "-A");
  const raw = serializeNativeDiagnosticMarkerImportIds(ids.concat("invalid"));
  const parsed = JSON.parse(raw);
  assert.equal(parsed.version, 1);
  assert.equal(parsed.ids.length, 4096);
  assert.equal(parsed.ids.at(-1), ids.at(-1));
});

test("clearing visible history does not erase the separate native marker import ledger", () => {
  const marker = { code: "MS-NATIVE-001", reportId: "MSR-ABC123-F", occurredAtUnixMs: now };
  const ledger = serializeNativeDiagnosticMarkerImportIds([marker.reportId]);
  const afterClear = prepareNativeDiagnosticMarkerImport([marker], ledger, now);
  assert.deepEqual(afterClear.entries, []);
  assert.deepEqual(afterClear.importedIds, [marker.reportId]);
});

test("serialized history round-trips only sanitized entries", () => {
  const raw = serializeDiagnosticHistory([{ ...incident(5), occurredAtUnixMs: now, message: "private text", path: "/private/file" }], now);
  const parsed = parseDiagnosticHistory(raw, now);
  assert.deepEqual(parsed, [{ ...incident(5), occurredAtUnixMs: now }]);
  assert.doesNotMatch(raw, /private text|private\/file/);
});

test("native incidents preserve their event time and are aged against the current time", () => {
  const eventTime = now - 2 * 24 * 60 * 60 * 1000;
  const retained = appendDiagnosticHistoryEntry([], incident(6), eventTime, now);
  assert.equal(retained[0].occurredAtUnixMs, eventTime);
  const expired = appendDiagnosticHistoryEntry([], incident(7), now - DIAGNOSTIC_HISTORY_RETENTION_MS - 1, now);
  assert.deepEqual(expired, []);
});


test("history search matches trusted title, stable code, and report ID", () => {
  const entries = [
    { ...incident(8), occurredAtUnixMs: now },
    { code: "MS-APP-001", reportId: "MSR-ABC-APP8", occurredAtUnixMs: now - 1 },
  ];
  assert.deepEqual(filterDiagnosticHistoryEntries(entries, "database").map((item) => item.code), ["MS-DB-001"]);
  assert.deepEqual(filterDiagnosticHistoryEntries(entries, "ms-app").map((item) => item.code), ["MS-APP-001"]);
  assert.deepEqual(filterDiagnosticHistoryEntries(entries, "APP8").map((item) => item.reportId), ["MSR-ABC-APP8"]);
  assert.deepEqual(filterDiagnosticHistoryEntries(entries, "missing"), []);
});

test("history severity filtering uses the trusted catalogue and supports all severities", () => {
  const entries = [
    { ...incident(9), occurredAtUnixMs: now },
    { code: "MS-APP-001", reportId: "MSR-ABC-APP9", occurredAtUnixMs: now - 1 },
    { code: "MS-NET-001", reportId: "MSR-ABC-NET9", occurredAtUnixMs: now - 2 },
  ];
  assert.deepEqual(filterDiagnosticHistoryEntries(entries, "", "critical").map((item) => item.code), ["MS-DB-001"]);
  assert.deepEqual(filterDiagnosticHistoryEntries(entries, "", "error").map((item) => item.code), ["MS-APP-001"]);
  assert.equal(filterDiagnosticHistoryEntries(entries, "", "all").length, 3);
});


test("incident details use only the trusted catalogue and include recovery guidance", () => {
  const database = getDiagnosticIncidentDetails("MS-DB-001");
  assert.equal(database.title, "Local database problem");
  assert.equal(database.severity, "critical");
  assert.match(database.description, /database operation/);
  assert.match(database.recovery, /Do not delete the database/);
  assert.equal(getDiagnosticIncidentDetails("MS-UNKNOWN-001"), null);
  assert.equal(getDiagnosticIncidentDetails("toString"), null);
  assert.equal(getDiagnosticIncidentDetails("constructor"), null);
});


function withTestLocalStorage(initialValues, run, failOnce = null) {
  const values = new Map(initialValues);
  let shouldFail = failOnce;
  const storage = {
    getItem(key) { return values.has(key) ? values.get(key) : null; },
    setItem(key, value) {
      if (shouldFail === "set:" + key) { shouldFail = null; throw new Error("simulated storage write failure"); }
      values.set(key, String(value));
    },
    removeItem(key) {
      if (shouldFail === "remove:" + key) { shouldFail = null; throw new Error("simulated storage removal failure"); }
      values.delete(key);
    },
  };
  const previousWindow = globalThis.window;
  globalThis.window = { localStorage: storage, dispatchEvent() { return true; } };
  try { run(values); }
  finally {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  }
}

test("native marker import batches history and ledger persistence and emits one notification", () => {
  const markers = Array.from({ length: 50 }, (_, index) => ({
    code: "MS-NATIVE-001",
    reportId: "MSR-ABC123-" + (index + 1).toString(36).toUpperCase(),
    occurredAtUnixMs: now - index,
  }));
  const writes = [];
  const values = new Map();
  const previousWindow = globalThis.window;
  let notifications = 0;
  globalThis.window = {
    localStorage: {
      getItem(key) { return values.get(key) ?? null; },
      setItem(key, value) { writes.push(key); values.set(key, String(value)); },
      removeItem(key) { values.delete(key); },
    },
    dispatchEvent() { notifications += 1; return true; },
  };
  try {
    assert.equal(importNativeDiagnosticMarkers(markers, now), true);
    assert.deepEqual(writes, [DIAGNOSTIC_HISTORY_STORAGE_KEY, DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY]);
    assert.equal(notifications, 1);
    assert.equal(parseDiagnosticHistory(values.get(DIAGNOSTIC_HISTORY_STORAGE_KEY), now).length, DIAGNOSTIC_HISTORY_LIMIT);
    assert.equal(JSON.parse(values.get(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY)).ids.length, 50);
  } finally {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  }
});

test("native marker import restores the previous history and ledger after a partial write failure", () => {
  const original = new Map([
    [DIAGNOSTIC_HISTORY_STORAGE_KEY, serializeDiagnosticHistory([
      { ...incident(41), occurredAtUnixMs: now - 1 },
    ], now)],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, serializeNativeDiagnosticMarkerImportIds(["MSR-ABC123-OLD"])],
  ]);
  const before = new Map(original);
  const previousWindow = globalThis.window;
  let shouldFail = true;
  globalThis.window = {
    localStorage: {
      getItem(key) { return original.get(key) ?? null; },
      setItem(key, value) {
        if (key === DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY && shouldFail) {
          shouldFail = false;
          throw new Error("simulated ledger write failure");
        }
        original.set(key, String(value));
      },
      removeItem(key) { original.delete(key); },
    },
    dispatchEvent() { return true; },
  };
  try {
    assert.equal(importNativeDiagnosticMarkers([{
      code: "MS-NATIVE-001", reportId: "MSR-ABC123-NEW", occurredAtUnixMs: now,
    }], now), false);
    assert.deepEqual(original, before);
  } finally {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  }
});

test("native marker import performs no writes when storage cannot be read", () => {
  let writes = 0;
  const previousWindow = globalThis.window;
  globalThis.window = {
    localStorage: {
      getItem() { throw new Error("simulated storage read failure"); },
      setItem() { writes += 1; },
      removeItem() { writes += 1; },
    },
    dispatchEvent() { return true; },
  };
  try {
    assert.equal(importNativeDiagnosticMarkers([], now), false);
    assert.equal(writes, 0);
  } finally {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  }
});

test("clear history refuses malformed or unsupported history without writing", () => {
  for (const raw of ["{broken", JSON.stringify({ version: 2, entries: [] }), " ".repeat(64 * 1024 + 1)]) {
    const values = new Map([[DIAGNOSTIC_HISTORY_STORAGE_KEY, raw]]);
    const previousWindow = globalThis.window;
    let writes = 0;
    globalThis.window = {
      localStorage: {
        getItem(key) { return values.get(key) ?? null; },
        setItem(key, value) { writes += 1; values.set(key, String(value)); },
        removeItem(key) { writes += 1; values.delete(key); },
      },
      dispatchEvent() { return true; },
    };
    try {
      assert.equal(clearDiagnosticHistory(), false);
      assert.equal(writes, 0);
      assert.equal(values.get(DIAGNOSTIC_HISTORY_STORAGE_KEY), raw);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("clear history refuses an unreadable native import ledger without writing", () => {
  for (const raw of ["{broken", JSON.stringify({ version: 2, ids: [] }), JSON.stringify({ version: 1, ids: ["invalid"] })]) {
    const values = new Map([
      [DIAGNOSTIC_HISTORY_STORAGE_KEY, serializeDiagnosticHistory([], now)],
      [DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, raw],
    ]);
    const previousWindow = globalThis.window;
    let writes = 0;
    globalThis.window = {
      localStorage: {
        getItem(key) { return values.get(key) ?? null; },
        setItem(key, value) { writes += 1; values.set(key, String(value)); },
        removeItem(key) { writes += 1; values.delete(key); },
      },
      dispatchEvent() { return true; },
    };
    try {
      assert.equal(clearDiagnosticHistory(), false);
      assert.equal(writes, 0);
      assert.equal(values.get(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY), raw);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});


test("native marker import refuses malformed clear cutoff and clear revision metadata", () => {
  const cases = [
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "not-a-timestamp"],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "-1"],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "9007199254740992"],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "01"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, "not-a-revision"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, "-1"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, "9007199254740992"],
  ];
  for (const [key, raw] of cases) {
    const values = new Map([[key, raw]]);
    const previousWindow = globalThis.window;
    let writes = 0;
    globalThis.window = {
      localStorage: {
        getItem(name) { return values.get(name) ?? null; },
        setItem(name, value) { writes += 1; values.set(name, String(value)); },
        removeItem(name) { writes += 1; values.delete(name); },
      },
      dispatchEvent() { return true; },
    };
    try {
      assert.equal(importNativeDiagnosticMarkers([{
        code: "MS-NATIVE-001", reportId: "MSR-ABC123-METADATA", occurredAtUnixMs: now,
      }], now), false);
      assert.equal(writes, 0);
      assert.equal(values.get(key), raw);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});


test("native marker clear cutoff getter distinguishes missing from corrupt metadata", () => {
  for (const [raw, expected] of [[null, 0], ["123", 123], ["corrupt", null], ["-1", null], ["01", null], ["9007199254740992", null]]) {
    const previousWindow = globalThis.window;
    globalThis.window = {
      localStorage: { getItem() { return raw; } },
    };
    try {
      assert.equal(getDiagnosticHistoryNativeMarkerClearBefore(), expected);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("history availability includes native recovery metadata integrity", () => {
  for (const [key, raw] of [
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "corrupt"],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "01"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, "corrupt"],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, "{broken"],
  ]) {
    const values = new Map([[key, raw]]);
    const previousWindow = globalThis.window;
    globalThis.window = {
      localStorage: {
        getItem(name) { return values.get(name) ?? null; },
        setItem(name, value) { values.set(name, String(value)); },
        removeItem(name) { values.delete(name); },
      },
      dispatchEvent() { return true; },
    };
    try {
      const state = readDiagnosticHistoryState();
      assert.equal(state.available, false);
      assert.deepEqual(state.entries, []);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("clear history refuses malformed cutoff and revision metadata without mutation", () => {
  for (const [key, raw] of [
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "corrupt"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, "corrupt"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, String(Number.MAX_SAFE_INTEGER)],
  ]) {
    const values = new Map([
      [DIAGNOSTIC_HISTORY_STORAGE_KEY, serializeDiagnosticHistory([{
        code: "MS-NATIVE-001", reportId: "MSR-ABC123-KEEP", occurredAtUnixMs: now,
      }], now)],
      [key, raw],
    ]);
    const before = new Map(values);
    const previousWindow = globalThis.window;
    let writes = 0;
    globalThis.window = {
      localStorage: {
        getItem(name) { return values.get(name) ?? null; },
        setItem(name, value) { writes += 1; values.set(name, String(value)); },
        removeItem(name) { writes += 1; values.delete(name); },
      },
      dispatchEvent() { return true; },
    };
    try {
      assert.equal(clearDiagnosticHistory(), false);
      assert.equal(writes, 0);
      assert.deepEqual(values, before);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("clear history persists suppression metadata before removing visible entries", () => {
  const visible = serializeDiagnosticHistory([
    { code: "MS-NATIVE-001", reportId: "MSR-ABC123-CLEAR1", occurredAtUnixMs: now },
    { code: "MS-DB-001", reportId: incident(20).reportId, occurredAtUnixMs: now },
  ], now);
  withTestLocalStorage([
    [DIAGNOSTIC_HISTORY_STORAGE_KEY, visible],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, serializeNativeDiagnosticMarkerImportIds(["MSR-ABC123-OLD"])],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "100"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, "4"],
  ], (values) => {
    assert.equal(clearDiagnosticHistory(), true);
    assert.equal(values.has(DIAGNOSTIC_HISTORY_STORAGE_KEY), false);
    assert.equal(values.get(DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY), "5");
    assert.ok(Number(values.get(DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY)) > 0);
    const ledger = JSON.parse(values.get(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY));
    assert.ok(ledger.ids.includes("MSR-ABC123-OLD"));
    assert.ok(ledger.ids.includes("MSR-ABC123-CLEAR1"));
  });
});

test("clear history restores its previous storage snapshot after a partial write failure", () => {
  const original = [
    [DIAGNOSTIC_HISTORY_STORAGE_KEY, serializeDiagnosticHistory([
      { code: "MS-NATIVE-001", reportId: "MSR-ABC123-ROLLBACK", occurredAtUnixMs: now },
    ], now)],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, serializeNativeDiagnosticMarkerImportIds(["MSR-ABC123-OLD"])],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "123"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, "9"],
  ];
  withTestLocalStorage(original, (values) => {
    const before = new Map(values);
    assert.equal(clearDiagnosticHistory(), false);
    assert.deepEqual(values, before);
  }, "remove:" + DIAGNOSTIC_HISTORY_STORAGE_KEY);
});


test("incident recording rejects invalid input before reading or mutating storage", () => {
  const currentTime = Date.now();
  const invalidCases = [
    [{ code: "MS-UNKNOWN-001", reportId: "MSR-ABC123-VALID" }, currentTime],
    [{ code: "MS-DB-001", reportId: "not-a-report" }, currentTime],
    [incident(30), -1],
    [incident(31), currentTime - DIAGNOSTIC_HISTORY_RETENTION_MS - 1],
    [incident(32), currentTime + 10 * 60 * 1000],
    [null, currentTime],
  ];
  for (const [candidate, occurredAtUnixMs] of invalidCases) {
    const previousWindow = globalThis.window;
    let reads = 0;
    let writes = 0;
    let notifications = 0;
    globalThis.window = {
      localStorage: {
        getItem() { reads += 1; return null; },
        setItem() { writes += 1; },
        removeItem() { writes += 1; },
      },
      dispatchEvent() { notifications += 1; return true; },
    };
    try {
      assert.equal(recordDiagnosticHistoryIncident(candidate, occurredAtUnixMs), false);
      assert.equal(reads, 0);
      assert.equal(writes, 0);
      assert.equal(notifications, 0);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("incident recording refuses to overwrite history when the storage read fails", () => {
  const previousWindow = globalThis.window;
  let writes = 0;
  globalThis.window = {
    localStorage: {
      getItem() { throw new Error("simulated storage read failure"); },
      setItem() { writes += 1; },
    },
    dispatchEvent() { return true; },
  };
  try {
    assert.equal(recordDiagnosticHistoryIncident(incident(30), now), false);
    assert.equal(writes, 0);
  } finally {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  }
});


test("incident recording refuses writes when any native recovery metadata is unreadable", () => {
  for (const [key, raw] of [
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY, "{broken"],
    [DIAGNOSTIC_HISTORY_NATIVE_MARKER_CLEAR_BEFORE_KEY, "corrupt"],
    [DIAGNOSTIC_HISTORY_CLEAR_REVISION_KEY, "corrupt"],
  ]) {
    const values = new Map([[DIAGNOSTIC_HISTORY_STORAGE_KEY, serializeDiagnosticHistory([
      { ...incident(40), occurredAtUnixMs: now - 1 },
    ], now)], [key, raw]]);
    const before = new Map(values);
    const previousWindow = globalThis.window;
    let writes = 0;
    globalThis.window = {
      localStorage: {
        getItem(name) { return values.get(name) ?? null; },
        setItem(name, value) { writes += 1; values.set(name, String(value)); },
      },
      dispatchEvent() { return true; },
    };
    try {
      assert.equal(recordDiagnosticHistoryIncident(incident(41), now), false);
      assert.equal(writes, 0);
      assert.deepEqual(values, before);
    } finally {
      if (previousWindow === undefined) delete globalThis.window;
      else globalThis.window = previousWindow;
    }
  }
});

test("incident recording reports persistence success when event notification fails", () => {
  const values = new Map([[DIAGNOSTIC_HISTORY_STORAGE_KEY, serializeDiagnosticHistory([
    { ...incident(31), occurredAtUnixMs: now - 1 },
  ], now)]]);
  const previousWindow = globalThis.window;
  globalThis.window = {
    localStorage: {
      getItem(key) { return values.get(key) ?? null; },
      setItem(key, value) { values.set(key, String(value)); },
    },
    dispatchEvent() { throw new Error("simulated event dispatch failure"); },
  };
  try {
    assert.equal(recordDiagnosticHistoryIncident(incident(32), now), true);
    assert.deepEqual(parseDiagnosticHistory(values.get(DIAGNOSTIC_HISTORY_STORAGE_KEY), now).map((entry) => entry.reportId), [
      incident(32).reportId, incident(31).reportId,
    ]);
  } finally {
    if (previousWindow === undefined) delete globalThis.window;
    else globalThis.window = previousWindow;
  }
});
