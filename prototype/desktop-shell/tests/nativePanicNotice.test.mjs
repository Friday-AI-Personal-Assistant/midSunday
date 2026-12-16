import test from "node:test";
import assert from "node:assert/strict";
import { DIAGNOSTIC_HISTORY_MAX_FUTURE_SKEW_MS, DIAGNOSTIC_HISTORY_RETENTION_MS } from "../src/diagnosticHistory.ts";
import {
  getNativePanicMarkerHandlingDecision,
  getNativePanicMarkerNoticeAction,
  getUnseenNativePanicMarker,
} from "../src/nativePanicNotice.ts";

const now = 1_800_000_000_000;
const marker = (sequence, occurredAtUnixMs = now) => ({
  code: "MS-NATIVE-001",
  reportId: "MSR-" + Math.floor(occurredAtUnixMs / 1000).toString(36).toUpperCase() + "-" + sequence,
  occurredAtUnixMs,
});

test("selects the newest valid recent marker and returns only approved fields", () => {
  const older = marker("A", now - 1000);
  const newest = marker("B", now);
  const result = getUnseenNativePanicMarker([
    older, newest,
    { ...marker("C"), code: "MS-APP-001", payload: "private" },
    { ...marker("D"), reportId: "invalid" },
  ], null, now);
  assert.deepEqual(result, newest);
  assert.deepEqual(Object.keys(result).sort(), ["code", "occurredAtUnixMs", "reportId"]);
});


test("native panic notice scans only the newest bounded marker tail", () => {
  const markers = Array.from({ length: 5000 }, (_, index) => marker(
    (index + 1).toString(36).toUpperCase(),
    now - (5000 - index),
  ));
  let inspected = 0;
  const bounded = new Proxy(markers, {
    get(target, property, receiver) {
      if (typeof property === "string" && /^\d+$/.test(property)) inspected += 1;
      return Reflect.get(target, property, receiver);
    },
  });
  const result = getUnseenNativePanicMarker(bounded, null, now);
  assert.equal(inspected, 4096);
  assert.equal(result?.reportId, markers.at(-1).reportId);
  assert.equal(result?.occurredAtUnixMs, now - 1);
});

test("accepts process-scoped native IDs while retaining legacy short IDs", () => {
  const current = marker("ABC123");
  const result = getUnseenNativePanicMarker([current], null, now);
  assert.equal(result?.reportId, current.reportId);
  const legacy = marker("A");
  assert.equal(getUnseenNativePanicMarker([legacy], null, now)?.reportId, legacy.reportId);
});

test("does not show the same marker again after it has been acknowledged", () => {
  const latest = marker("SEEN");
  assert.equal(getUnseenNativePanicMarker([latest], latest.reportId, now), null);
});

test("native panic notice shares the history retention and future-skew boundaries", () => {
  const oldestRetained = marker("OLDEST", now - DIAGNOSTIC_HISTORY_RETENTION_MS);
  const furthestFuture = marker("FUTUREBOUNDARY", now + DIAGNOSTIC_HISTORY_MAX_FUTURE_SKEW_MS);
  assert.equal(getUnseenNativePanicMarker([oldestRetained], null, now)?.reportId, oldestRetained.reportId);
  assert.equal(getUnseenNativePanicMarker([furthestFuture], null, now)?.reportId, furthestFuture.reportId);
  assert.equal(getUnseenNativePanicMarker([
    marker("TOOOLD", now - DIAGNOSTIC_HISTORY_RETENTION_MS - 1),
  ], null, now), null);
  assert.equal(getUnseenNativePanicMarker([
    marker("TOOFUTURE", now + DIAGNOSTIC_HISTORY_MAX_FUTURE_SKEW_MS + 1),
  ], null, now), null);
});

test("ignores expired, future-dated, malformed and unknown markers", () => {
  const expired = marker("OLD", now - 31 * 24 * 60 * 60 * 1000);
  const future = marker("FUTURE", now + 10 * 60 * 1000);
  const unknown = { ...marker("UNKNOWN"), code: "MS-UNKNOWN-001" };
  assert.equal(getUnseenNativePanicMarker([expired, future, unknown, null], null, now), null);
});

test("invalid marker collections or clocks fail closed", () => {
  assert.equal(getUnseenNativePanicMarker(null, null, now), null);
  assert.equal(getUnseenNativePanicMarker([marker("A")], null, -1), null);
});

test("requires a stable readable clear revision before handling a marker", () => {
  const current = marker("REVISION");
  assert.equal(getNativePanicMarkerHandlingDecision(current, null, null, 0), "unavailable");
  assert.equal(getNativePanicMarkerHandlingDecision(current, "2", "3", 0), "stale");
  assert.equal(getNativePanicMarkerHandlingDecision(current, "2", "2", null), "unavailable");
});

test("rejects malformed or unsafe clear revisions instead of acknowledging a marker", () => {
  const current = marker("BADREVISION");
  for (const revision of ["", "01", "-1", "1.0", "9007199254740992", "12345678901234567"]) {
    assert.equal(getNativePanicMarkerHandlingDecision(current, revision, revision, 0), "unavailable");
  }
  assert.equal(getNativePanicMarkerHandlingDecision(current, "0", "0", 0), "record");
  assert.equal(getNativePanicMarkerHandlingDecision(current, "1", "1", 0), "record");
  assert.equal(getNativePanicMarkerHandlingDecision(current, "9007199254740991", "9007199254740991", 0), "record");
  assert.equal(getNativePanicMarkerHandlingDecision(current, "0", "0", now), "suppressed");
});

test("marker handling rejects noncanonical report IDs and unrelated diagnostic codes", () => {
  const current = marker("IDENTITY");
  assert.equal(getNativePanicMarkerHandlingDecision({
    ...current, reportId: current.reportId + "\n",
  }, "2", "2", 0), "unavailable");
  assert.equal(getNativePanicMarkerHandlingDecision({
    ...current, code: "MS-APP-001",
  }, "2", "2", 0), "unavailable");
});

test("notice acknowledgement requires persistence unless the marker was intentionally suppressed", () => {
  assert.equal(getNativePanicMarkerNoticeAction("stale", false), "discard");
  assert.equal(getNativePanicMarkerNoticeAction("unavailable", false), "show");
  assert.equal(getNativePanicMarkerNoticeAction("record", false), "show");
  assert.equal(getNativePanicMarkerNoticeAction("record", true), "acknowledge");
  assert.equal(getNativePanicMarkerNoticeAction("suppressed", false), "acknowledge");
});

test("records only markers newer than the valid history-clear cutoff", () => {
  const current = marker("NEW", now);
  assert.equal(getNativePanicMarkerHandlingDecision(current, "4", "4", now - 1), "record");
  assert.equal(getNativePanicMarkerHandlingDecision(current, "4", "4", now), "suppressed");
  assert.equal(getNativePanicMarkerHandlingDecision(marker("OLD", now - 1), "4", "4", now), "suppressed");
});

test("rejects invalid marker timestamps and clear cutoffs", () => {
  const current = marker("INVALID");
  assert.equal(getNativePanicMarkerHandlingDecision({ ...current, occurredAtUnixMs: -1 }, "1", "1", 0), "unavailable");
  assert.equal(getNativePanicMarkerHandlingDecision(current, "1", "1", -1), "unavailable");
});
