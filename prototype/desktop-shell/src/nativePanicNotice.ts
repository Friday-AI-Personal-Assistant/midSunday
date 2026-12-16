import {
  DIAGNOSTIC_HISTORY_MAX_FUTURE_SKEW_MS,
  DIAGNOSTIC_HISTORY_RETENTION_MS,
  isValidDiagnosticHistoryClearRevision,
} from "./diagnosticHistory.ts";
import { isValidDiagnosticReportId } from "./diagnosticErrors.ts";

export type NativePanicMarker = {
  code: string;
  reportId: string;
  occurredAtUnixMs: number;
};

export type NativePanicMarkerHandlingDecision = "stale" | "unavailable" | "record" | "suppressed";
export type NativePanicMarkerNoticeAction = "discard" | "show" | "acknowledge";

/** Keeps notice acknowledgement coupled to successful persistence or intentional suppression. */
export function getNativePanicMarkerNoticeAction(
  decision: NativePanicMarkerHandlingDecision,
  historyPersisted: boolean,
): NativePanicMarkerNoticeAction {
  if (decision === "stale") return "discard";
  if (decision === "unavailable") return "show";
  if (decision === "record") return historyPersisted ? "acknowledge" : "show";
  return "acknowledge";
}

export const NATIVE_PANIC_NOTICE_LAST_SEEN_KEY = "midsunday-native-panic-notice-v1";
// Keep frontend marker inspection aligned with the bounded native import ledger.
const MAX_NATIVE_PANIC_MARKERS_TO_INSPECT = 4096;

/** Selects only the newest recent native panic marker, never its raw log content. */
export function getUnseenNativePanicMarker(
  markers: unknown,
  lastSeenReportId: string | null,
  nowUnixMs: number,
): NativePanicMarker | null {
  if (!Array.isArray(markers) || !Number.isSafeInteger(nowUnixMs) || nowUnixMs < 0) return null;
  // The native reader returns markers oldest-first. Inspect only the newest bounded tail
  // and select in one pass instead of filtering and sorting the entire IPC result.
  const firstIndex = Math.max(0, markers.length - MAX_NATIVE_PANIC_MARKERS_TO_INSPECT);
  let latest: NativePanicMarker | null = null;
  for (let index = firstIndex; index < markers.length; index += 1) {
    const value: unknown = markers[index];
    if (!value || typeof value !== "object") continue;
    const marker = value as Record<string, unknown>;
    if (marker.code !== "MS-NATIVE-001"
      || !isValidDiagnosticReportId(marker.reportId)
      || !Number.isSafeInteger(marker.occurredAtUnixMs)
      || (marker.occurredAtUnixMs as number) < Math.max(0, nowUnixMs - DIAGNOSTIC_HISTORY_RETENTION_MS)
      || (marker.occurredAtUnixMs as number) > nowUnixMs + DIAGNOSTIC_HISTORY_MAX_FUTURE_SKEW_MS) continue;
    if (latest === null || (marker.occurredAtUnixMs as number) > latest.occurredAtUnixMs) {
      latest = {
        code: "MS-NATIVE-001",
        reportId: marker.reportId as string,
        occurredAtUnixMs: marker.occurredAtUnixMs as number,
      };
    }
  }
  if (!latest || latest.reportId === lastSeenReportId) return null;
  return latest;
}

/**
 * Prevents a late native-marker response from crossing a history clear. A marker
 * is acknowledged only when its history write succeeded or a valid clear cutoff
 * proves that it was intentionally suppressed.
 */
export function getNativePanicMarkerHandlingDecision(
  marker: NativePanicMarker,
  requestClearRevision: string | null,
  currentClearRevision: string | null,
  clearBeforeUnixMs: number | null,
): NativePanicMarkerHandlingDecision {
  if (marker.code !== "MS-NATIVE-001" || !isValidDiagnosticReportId(marker.reportId)
    || requestClearRevision === null || currentClearRevision === null
    || !isValidDiagnosticHistoryClearRevision(requestClearRevision) || !isValidDiagnosticHistoryClearRevision(currentClearRevision)
    || clearBeforeUnixMs === null || !Number.isSafeInteger(clearBeforeUnixMs) || clearBeforeUnixMs < 0
    || !Number.isSafeInteger(marker.occurredAtUnixMs) || marker.occurredAtUnixMs < 0) {
    return "unavailable";
  }
  if (currentClearRevision !== requestClearRevision) return "stale";
  return marker.occurredAtUnixMs > clearBeforeUnixMs ? "record" : "suppressed";
}
