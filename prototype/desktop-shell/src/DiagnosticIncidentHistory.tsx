import { useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { getDiagnosticErrorDefinition } from "./diagnosticErrors";
import {
  clearDiagnosticHistory, DIAGNOSTIC_HISTORY_CHANGED_EVENT, readDiagnosticHistory, recordDiagnosticHistoryIncident,
  type DiagnosticHistoryEntry,
} from "./diagnosticHistory";

export function DiagnosticIncidentHistory() {
  const [entries, setEntries] = useState<DiagnosticHistoryEntry[]>([]);
  const [status, setStatus] = useState("");
  useEffect(() => {
    let active = true;
    const refresh = () => setEntries(readDiagnosticHistory());
    refresh();
    void invoke<Array<{ code: string; reportId: string; occurredAtUnixMs: number }>>("get_native_diagnostic_markers")
      .then((markers) => {
        if (!active || !Array.isArray(markers)) return;
        for (const marker of markers) {
          if (marker?.code === "MS-NATIVE-001" && typeof marker.reportId === "string"
            && Number.isSafeInteger(marker.occurredAtUnixMs)) {
            recordDiagnosticHistoryIncident(marker, marker.occurredAtUnixMs);
          }
        }
        refresh();
      })
      .catch(() => { /* Native marker history is optional; never block the Diagnostics view. */ });
    window.addEventListener(DIAGNOSTIC_HISTORY_CHANGED_EVENT, refresh);
    window.addEventListener("storage", refresh);
    return () => {
      active = false;
      window.removeEventListener(DIAGNOSTIC_HISTORY_CHANGED_EVENT, refresh);
      window.removeEventListener("storage", refresh);
    };
  }, []);
  function clearHistory() {
    if (clearDiagnosticHistory()) { setStatus("Local diagnostic history cleared."); setEntries([]); }
    else setStatus("Could not clear diagnostic history from local storage.");
  }
  return <div className="diagnostic-history" aria-label="Recent diagnostic incidents">
    <div className="diagnostic-history-heading">
      <div><strong>Recent diagnostic history</strong><small>Stored on this device only. Keeps up to 50 incidents for 30 days.</small></div>
      <button type="button" className="secondary-action" onClick={clearHistory} disabled={entries.length === 0}>Clear history</button>
    </div>
    {entries.length === 0
      ? <p className="settings-footnote">No recorded diagnostic incidents. Only stable error codes, report IDs, and dates are stored.</p>
      : <ul className="diagnostic-history-list">{entries.map((entry) => {
        const definition = getDiagnosticErrorDefinition(entry.code);
        if (!definition) return null;
        return <li key={entry.reportId}>
          <div><strong>{definition.title}</strong><small>{entry.code} · {definition.severity}</small></div>
          <code>{entry.reportId}</code>
          <time dateTime={new Date(entry.occurredAtUnixMs).toISOString()}>{new Date(entry.occurredAtUnixMs).toLocaleString()}</time>
        </li>;
      })}</ul>}
    {status && <small role="status">{status}</small>}
    <small className="settings-footnote">Native panic markers are read from the bounded local log when this panel opens. Only validated error codes, report IDs, and timestamps are added. History excludes messages, stack traces, file paths, model names, credentials, and private content. It is not uploaded or included in diagnostic exports.</small>
  </div>;
}
