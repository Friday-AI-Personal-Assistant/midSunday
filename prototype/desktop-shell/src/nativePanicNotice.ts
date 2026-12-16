import { isValidDiagnosticHistoryClearRevision } from "./diagnosticHistory.ts";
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
const MAX_FUTURE_SKEW_MS = 5 * 60 * 1000;
const MAX_NOTICE_AGE_MS = 30 * 24 * 60 * 60 * 1000;

/** Selects only the newest recent native panic marker, never its raw log content. */
export function getUnseenNativePanicMarker(
  markers: unknown,
  lastSeenReportId: string | null,
  nowUnixMs: number,
): NativePanicMarker | null {
  if (!Array.isArray(markers) || !Number.isSafeInteger(nowUnixMs) || nowUnixMs < 0) return null;
  const valid = markers.filter((value): value is NativePanicMarker => {
    if (!value || typeof value !== "object") return false;
    const marker = value as Record<string, unknown>;
    return marker.code === "MS-NATIVE-001"
      && isValidDiagnosticReportId(marker.reportId)
      && Number.isSafeInteger(marker.occurredAtUnixMs)
      && (marker.occurredAtUnixMs as number) >= Math.max(0, nowUnixMs - MAX_NOTICE_AGE_MS)
      && (marker.occurredAtUnixMs as number) <= nowUnixMs + MAX_FUTURE_SKEW_MS;
  });
  valid.sort((a, b) => b.occurredAtUnixMs - a.occurredAtUnixMs);
  const latest = valid[0];
  if (!latest || latest.reportId === lastSeenReportId) return null;
  return { code: latest.code, reportId: latest.reportId, occurredAtUnixMs: latest.occurredAtUnixMs };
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
