import { useEffect, useState } from "react";
import { getDiagnosticErrorDefinition } from "./diagnosticErrors";
import {
  clearDiagnosticHistory, DIAGNOSTIC_HISTORY_CHANGED_EVENT, readDiagnosticHistory,
  type DiagnosticHistoryEntry,
} from "./diagnosticHistory";

export function DiagnosticIncidentHistory() {
  const [entries, setEntries] = useState<DiagnosticHistoryEntry[]>([]);
  const [status, setStatus] = useState("");
  useEffect(() => {
    const refresh = () => setEntries(readDiagnosticHistory());
    refresh();
    window.addEventListener(DIAGNOSTIC_HISTORY_CHANGED_EVENT, refresh);
    window.addEventListener("storage", refresh);
    return () => {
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
    <small className="settings-footnote">History excludes messages, stack traces, file paths, model names, credentials, and private content. It is not uploaded or included in diagnostic exports.</small>
  </div>;
}
