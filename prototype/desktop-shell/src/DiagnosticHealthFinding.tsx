import { useEffect, useState } from "react";
import {
  createDiagnosticIncident,
  formatDiagnosticIncidentSummary,
  getDiagnosticErrorDefinition,
} from "./diagnosticErrors";
import { recordDiagnosticHistoryIncident } from "./diagnosticHistory";
import { DiagnosticSeverityLabel } from "./DiagnosticSeverityLabel";

type Props = {
  title: string;
  level: "attention" | "info";
  message: string;
  code?: string;
  actionLabel?: string;
  onAction?: () => void;
};

/** A single health finding with a copyable, catalogue-only diagnostic summary. */
export function DiagnosticHealthFinding({ title, level, message, code, actionLabel, onAction }: Props) {
  const [incident] = useState(() => {
    if (!code || !getDiagnosticErrorDefinition(code)) return null;
    return createDiagnosticIncident(code, Date.now(), Math.random().toString(36).slice(2, 8));
  });
  const [copyStatus, setCopyStatus] = useState("");
  useEffect(() => { if (incident) recordDiagnosticHistoryIncident(incident); }, [incident]);
  const definition = code ? getDiagnosticErrorDefinition(code) : null;

  async function copyDetails() {
    if (!incident) return;
    const summary = formatDiagnosticIncidentSummary(incident.code, incident.reportId);
    if (!summary) {
      setCopyStatus("A safe diagnostic summary is not available for this finding.");
      return;
    }
    try {
      if (!navigator.clipboard?.writeText) {
        setCopyStatus("Clipboard access is unavailable. You can copy the code and report ID above.");
        return;
      }
      await navigator.clipboard.writeText(summary);
      setCopyStatus("Diagnostic details copied. Review them before sharing.");
    } catch {
      setCopyStatus("Could not access the clipboard. You can copy the code and report ID above.");
    }
  }

  return (
    <li className={"diagnostics-finding diagnostics-finding-" + level}>
      <span>{level === "attention" ? "Review" : "Note"}</span>
      <div>
        <strong>{title}</strong>
        {code && definition && <>
          <small className="diagnostics-finding-code">{code}</small>
          <DiagnosticSeverityLabel severity={definition.severity} />
        </>}
        <p>{message}</p>
        {incident && <div className="diagnostic-finding-incident">
          <small>Report ID: <code>{incident.reportId}</code></small>
          <button className="diagnostic-finding-action" type="button" onClick={() => void copyDetails()}>Copy diagnostic details</button>
          {copyStatus && <small role="status">{copyStatus}</small>}
        </div>}
        {actionLabel && onAction && <button className="diagnostic-finding-action" type="button" onClick={onAction}>{actionLabel} <span aria-hidden="true">→</span></button>}
      </div>
    </li>
  );
}
