export type NativePanicMarker = {
  code: string;
  reportId: string;
  occurredAtUnixMs: number;
};

export const NATIVE_PANIC_NOTICE_LAST_SEEN_KEY = "midsunday-native-panic-notice-v1";
const REPORT_ID_PATTERN = /^MSR-[0-9A-Z]+-[A-Z0-9]{1,13}$/;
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
      && typeof marker.reportId === "string" && REPORT_ID_PATTERN.test(marker.reportId)
      && Number.isSafeInteger(marker.occurredAtUnixMs)
      && (marker.occurredAtUnixMs as number) >= Math.max(0, nowUnixMs - MAX_NOTICE_AGE_MS)
      && (marker.occurredAtUnixMs as number) <= nowUnixMs + MAX_FUTURE_SKEW_MS;
  });
  valid.sort((a, b) => b.occurredAtUnixMs - a.occurredAtUnixMs);
  const latest = valid[0];
  if (!latest || latest.reportId === lastSeenReportId) return null;
  return { code: latest.code, reportId: latest.reportId, occurredAtUnixMs: latest.occurredAtUnixMs };
}
