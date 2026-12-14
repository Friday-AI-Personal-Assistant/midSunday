import { useEffect, useState } from "react";
import {
  createDiagnosticIncident,
  getDiagnosticErrorDefinition,
  getRuntimeDiagnosticCode,
} from "./diagnosticErrors";
import { recordDiagnosticHistoryIncident } from "./diagnosticHistory";
import { DiagnosticSeverityLabel } from "./DiagnosticSeverityLabel";

/** Presents a recognised runtime failure without exposing raw native error strings or paths. */
export function RuntimeFailureNotice() {
  const [incident] = useState(() => {
    const code = getRuntimeDiagnosticCode("failed");
    return code
      ? createDiagnosticIncident(code, Date.now(), Math.random().toString(36).slice(2, 8))
      : null;
  });
  const [copyStatus, setCopyStatus] = useState("");
  useEffect(() => { if (incident) recordDiagnosticHistoryIncident(incident); }, [incident]);
  if (!incident) return null;
  const incidentCode = incident.code;
  const incidentReportId = incident.reportId;
  const definition = getDiagnosticErrorDefinition(incidentCode);
  if (!definition) return null;
  // Copy narrowed catalogue fields into stable values before entering the async callback.
  const incidentTitle = definition.title;
  const incidentMessage = definition.userMessage;
  const incidentRecovery = definition.recovery;

  async function copyDetails() {
    const details = [
      "midSunday diagnostic incident",
      `Error code: ${incidentCode}`,
      `Report ID: ${incidentReportId}`,
      `Issue: ${incidentTitle}`,
      `Description: ${incidentMessage}`,
      `Suggested action: ${incidentRecovery}`,
    ].join("\n");
    try {
      if (!navigator.clipboard?.writeText) {
        setCopyStatus("Clipboard access is unavailable. You can copy the code and report ID above.");
        return;
      }
      await navigator.clipboard.writeText(details);
      setCopyStatus("Diagnostic details copied. Review them before sharing.");
    } catch {
      setCopyStatus("Could not access the clipboard. You can copy the code and report ID above.");
    }
  }

  return (
    <section className="runtime-diagnostic-notice" role="alert" aria-live="assertive">
      <strong>{incidentTitle}</strong>
      <DiagnosticSeverityLabel severity={definition.severity} />
      <p>{incidentMessage}</p>
      <dl>
        <div><dt>Error code</dt><dd>{incidentCode}</dd></div>
        <div><dt>Report ID</dt><dd>{incidentReportId}</dd></div>
      </dl>
      <p className="runtime-diagnostic-recovery">{incidentRecovery}</p>
      <button type="button" className="secondary-action" onClick={() => void copyDetails()}>Copy error details</button>
      {copyStatus && <small role="status">{copyStatus}</small>}
    </section>
  );
}
