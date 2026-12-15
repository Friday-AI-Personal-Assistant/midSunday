import { useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { formatDiagnosticIncidentSummary, getDiagnosticErrorDefinition } from "./diagnosticErrors";
import { DiagnosticSeverityLabel } from "./DiagnosticSeverityLabel";
import {
  clearDiagnosticHistory, DIAGNOSTIC_HISTORY_CHANGED_EVENT, DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY,
  filterDiagnosticHistoryEntries, getDiagnosticHistoryClearRevision, getDiagnosticHistoryNativeMarkerClearBefore, getDiagnosticIncidentDetails,
  prepareNativeDiagnosticMarkerImport, readDiagnosticHistory, recordDiagnosticHistoryIncident,
  serializeNativeDiagnosticMarkerImportIds, type DiagnosticHistoryEntry,
} from "./diagnosticHistory";

export function DiagnosticIncidentHistory() {
  const [entries, setEntries] = useState<DiagnosticHistoryEntry[]>([]);
  const [status, setStatus] = useState("");
  const [query, setQuery] = useState("");
  const [severity, setSeverity] = useState<"all" | "info" | "warning" | "error" | "critical">("all");
  const [expandedReportIds, setExpandedReportIds] = useState<Set<string>>(() => new Set());
  const visibleEntries = filterDiagnosticHistoryEntries(entries, query, severity);
  useEffect(() => {
    let active = true;
    const refresh = () => setEntries(readDiagnosticHistory());
    refresh();
    const clearRevisionAtRequest = getDiagnosticHistoryClearRevision();
    void invoke<Array<{ code: string; reportId: string; occurredAtUnixMs: number }>>("get_native_diagnostic_markers")
      .then((markers) => {
        if (!active || !Array.isArray(markers)
          || getDiagnosticHistoryClearRevision() !== clearRevisionAtRequest) return;
        let importedRaw: string | null = null;
        try { importedRaw = window.localStorage.getItem(DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY); }
        catch { return; }
        const plan = prepareNativeDiagnosticMarkerImport(markers, importedRaw, Date.now(), getDiagnosticHistoryNativeMarkerClearBefore());
        for (const marker of plan.entries) {
          if (!recordDiagnosticHistoryIncident(marker, marker.occurredAtUnixMs)) return;
        }
        try {
          window.localStorage.setItem(
            DIAGNOSTIC_HISTORY_NATIVE_MARKER_IMPORT_KEY,
            serializeNativeDiagnosticMarkerImportIds(plan.importedIds),
          );
        } catch { /* The visible history remains local; a later open can retry the bounded import. */ }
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
  function toggleIncidentDetails(reportId: string) {
    setExpandedReportIds((current) => {
      const next = new Set(current);
      if (next.has(reportId)) next.delete(reportId);
      else next.add(reportId);
      return next;
    });
  }
  async function openDiagnosticLogFolder() {
    try {
      await invoke("open_diagnostic_log_folder");
      setStatus("Opened the local diagnostic folder. It may be empty until a native panic marker is recorded.");
    } catch {
      setStatus("The local diagnostic folder could not be opened. No files were changed.");
    }
  }
  async function copyIncidentSummary(entry: DiagnosticHistoryEntry) {
    const summary = formatDiagnosticIncidentSummary(entry.code, entry.reportId);
    if (!summary) { setStatus("This incident cannot be copied because its diagnostic details are unavailable."); return; }
    try {
      await navigator.clipboard.writeText(summary);
      setStatus("Privacy-safe incident summary copied. No raw error details were included.");
    } catch {
      setStatus("Clipboard access is unavailable. The incident remains stored locally.");
    }
  }
  function clearHistory() {
    if (clearDiagnosticHistory()) { setStatus("Local incident history cleared. Native diagnostic log files remain on this device."); setEntries([]); }
    else setStatus("Could not clear diagnostic history from local storage.");
  }
  return <div className="diagnostic-history" aria-label="Recent diagnostic incidents">
    <div className="diagnostic-history-heading">
      <div><strong>Recent diagnostic history</strong><small>Stored on this device only. Keeps up to 50 incidents for 30 days.</small></div>
      <div className="diagnostic-history-heading-actions">
        <button type="button" className="secondary-action" onClick={() => void openDiagnosticLogFolder()}>Open log folder</button>
        <button type="button" className="secondary-action" onClick={clearHistory} disabled={entries.length === 0}>Clear history</button>
      </div>
    </div>
    {entries.length > 0 && <div className="diagnostic-history-filters">
      <input type="search" value={query} onChange={(event) => setQuery(event.target.value)} placeholder="Search title, error code, or report ID" aria-label="Search diagnostic history" />
      <select value={severity} onChange={(event) => setSeverity(event.target.value as typeof severity)} aria-label="Filter diagnostic history by severity">
        <option value="all">All severities</option><option value="info">Informational</option><option value="warning">Warning</option><option value="error">Error</option><option value="critical">Critical</option>
      </select>
    </div>}
    {entries.length === 0
      ? <p className="settings-footnote">No recorded diagnostic incidents. Only stable error codes, report IDs, and dates are stored.</p>
      : visibleEntries.length === 0
        ? <p className="settings-footnote">No incidents match this search or severity filter.</p>
        : <ul className="diagnostic-history-list">{visibleEntries.map((entry) => {
        const definition = getDiagnosticErrorDefinition(entry.code);
        const details = getDiagnosticIncidentDetails(entry.code);
        if (!definition || !details) return null;
        const detailsId = "diagnostic-incident-" + entry.reportId;
        const expanded = expandedReportIds.has(entry.reportId);
        return <li key={entry.reportId}>
          <div><strong>{definition.title}</strong><small>{entry.code}</small><DiagnosticSeverityLabel severity={definition.severity} /></div>
          <code>{entry.reportId}</code>
          <time dateTime={new Date(entry.occurredAtUnixMs).toISOString()}>{new Date(entry.occurredAtUnixMs).toLocaleString()}</time>
          <div className="diagnostic-history-item-actions">
            <button type="button" className="secondary-action" aria-expanded={expanded} aria-controls={detailsId} onClick={() => toggleIncidentDetails(entry.reportId)}>{expanded ? "Hide details" : "What happened?"}</button>
            <button type="button" className="secondary-action" onClick={() => void copyIncidentSummary(entry)}>Copy safe summary</button>
          </div>
          {expanded && <div className="diagnostic-history-details" id={detailsId}>
            <div><strong>What happened</strong><p>{details.description}</p></div>
            <div><strong>What to try next</strong><p>{details.recovery}</p></div>
            <small>Guidance comes from the built-in diagnostic catalogue. It does not use private error text or inspect your files.</small>
          </div>}
        </li>;
      })}</ul>}
    {status && <small role="status">{status}</small>}
    <small className="settings-footnote">Native panic markers are read from the bounded local log when this panel opens. Use Open log folder to inspect the device-local diagnostic files; no files are uploaded or changed by opening the folder. Only validated error codes, report IDs, and timestamps are added. Clearing history does not delete native diagnostic log files; previously imported markers are not re-added. History excludes messages, stack traces, file paths, model names, credentials, and private content. It is not uploaded or included in diagnostic exports.</small>
  </div>;
}
