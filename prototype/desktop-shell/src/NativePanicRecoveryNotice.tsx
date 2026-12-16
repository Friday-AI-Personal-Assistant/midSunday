import { useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { formatDiagnosticIncidentSummary, getDiagnosticErrorDefinition } from "./diagnosticErrors";
import { getDiagnosticHistoryClearRevision, getDiagnosticHistoryNativeMarkerClearBefore, recordDiagnosticHistoryIncident } from "./diagnosticHistory";
import { getNativePanicMarkerHandlingDecision, getUnseenNativePanicMarker, NATIVE_PANIC_NOTICE_LAST_SEEN_KEY, type NativePanicMarker } from "./nativePanicNotice";
import { DiagnosticSeverityLabel } from "./DiagnosticSeverityLabel";

export function NativePanicRecoveryNotice() {
  const [marker, setMarker] = useState<NativePanicMarker | null>(null);
  const [copyStatus, setCopyStatus] = useState("");

  useEffect(() => {
    let active = true;
    const clearRevisionAtRequest = getDiagnosticHistoryClearRevision();
    void invoke<unknown>("get_native_diagnostic_markers").then((markers) => {
      if (!active || !Array.isArray(markers)) return;
      let lastSeen: string | null = null;
      try { lastSeen = window.localStorage.getItem(NATIVE_PANIC_NOTICE_LAST_SEEN_KEY); }
      catch { /* The notice can still be shown when local storage is unavailable. */ }
      const latest = getUnseenNativePanicMarker(markers, lastSeen, Date.now());
      if (!latest || !active) return;

      const decision = getNativePanicMarkerHandlingDecision(
        latest,
        clearRevisionAtRequest,
        getDiagnosticHistoryClearRevision(),
        getDiagnosticHistoryNativeMarkerClearBefore(),
      );
      // A clear that happened while native markers were loading invalidates this response.
      if (decision === "stale") return;

      // Do not acknowledge a marker until its history record is safely persisted.
      // If storage is unavailable, show the notice but allow the next launch to retry.
      if (decision === "unavailable"
        || (decision === "record" && !recordDiagnosticHistoryIncident(latest, latest.occurredAtUnixMs))) {
        setMarker(latest);
        return;
      }

      try { window.localStorage.setItem(NATIVE_PANIC_NOTICE_LAST_SEEN_KEY, latest.reportId); }
      catch { /* The current session still receives the recovery notice; a later launch may retry. */ }
      setMarker(latest);
    }).catch(() => { /* Native crash markers are optional and never block startup. */ });
    return () => { active = false; };
  }, []);

  const currentMarker = marker;
  if (!currentMarker) return null;
  const definition = getDiagnosticErrorDefinition(currentMarker.code);
  if (!definition) return null;
  // Capture narrowed primitive values so the async clipboard callback never closes over a nullable state value.
  const markerCode = currentMarker.code;
  const markerReportId = currentMarker.reportId;
  async function copyDetails() {
    const summary = formatDiagnosticIncidentSummary(markerCode, markerReportId);
    if (!summary) return;
    try {
      await navigator.clipboard.writeText(summary);
      setCopyStatus("Safe diagnostic details copied.");
    } catch {
      setCopyStatus("Clipboard access is unavailable. You can copy the error code and report ID above.");
    }
  }

  return <aside className="native-panic-recovery" role="alert" aria-live="assertive">
    <div className="native-panic-recovery-heading">
      <strong>midSunday closed unexpectedly</strong>
      <DiagnosticSeverityLabel severity={definition.severity} />
      <button type="button" className="secondary-action" onClick={() => setMarker(null)}>Dismiss</button>
    </div>
    <p>A previous session recorded a native application failure. Your conversations and model files have not been changed by this notice.</p>
    <div className="native-panic-recovery-identity"><code>{currentMarker.code}</code><code>{currentMarker.reportId}</code><time dateTime={new Date(currentMarker.occurredAtUnixMs).toISOString()}>{new Date(currentMarker.occurredAtUnixMs).toLocaleString()}</time></div>
    <p>{definition.recovery}</p>
    <button type="button" className="secondary-action" onClick={() => void copyDetails()}>Copy safe error details</button>
    {copyStatus && <small role="status">{copyStatus}</small>}
    <small>Only a content-free local panic marker was found. This does not identify the underlying cause or detect every type of crash.</small>
  </aside>;
}
