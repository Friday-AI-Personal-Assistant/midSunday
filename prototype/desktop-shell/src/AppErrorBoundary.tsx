import React from "react";
import { createDiagnosticIncident, getDiagnosticErrorDefinition } from "./diagnosticErrors";
import { DiagnosticSeverityLabel } from "./DiagnosticSeverityLabel";

type DiagnosticIncident = { code: string; reportId: string };
type AppErrorBoundaryState = {
  hasError: boolean;
  incident: DiagnosticIncident | null;
  copyStatus: string;
};

/** Keeps a render failure inside the React tree from blanking the entire desktop window. */
export default class AppErrorBoundary extends React.Component<
  { children: React.ReactNode },
  AppErrorBoundaryState
> {
  state: AppErrorBoundaryState = { hasError: false, incident: null, copyStatus: "" };

  static getDerivedStateFromError(): AppErrorBoundaryState {
    return {
      hasError: true,
      incident: createDiagnosticIncident("MS-UI-001", Date.now(), Math.random().toString(36).slice(2, 8)),
      copyStatus: "",
    };
  }

  async copyIncidentDetails() {
    const incident = this.state.incident;
    if (!incident) return;
    const definition = getDiagnosticErrorDefinition(incident.code);
    const details = [
      "midSunday diagnostic incident",
      `Error code: ${incident.code}`,
      `Report ID: ${incident.reportId}`,
      `Issue: ${definition?.title ?? "Unexpected application error"}`,
      `Description: ${definition?.userMessage ?? "The application encountered an unexpected problem."}`,
      `Suggested action: ${definition?.recovery ?? "Reload the application. If it continues, contact support with this code and report ID."}`,
    ].join("\n");
    try {
      if (!navigator.clipboard?.writeText) {
        this.setState({ copyStatus: "Clipboard access is unavailable. You can copy the code and report ID above." });
        return;
      }
      await navigator.clipboard.writeText(details);
      this.setState({ copyStatus: "Diagnostic details copied. Review them before sharing." });
    } catch {
      this.setState({ copyStatus: "Could not access the clipboard. You can copy the code and report ID above." });
    }
  }

  render() {
    if (this.state.hasError) {
      const incident = this.state.incident;
      const definition = incident ? getDiagnosticErrorDefinition(incident.code) : null;
      return (
        <main className="app-crash-screen" role="alert" aria-labelledby="app-crash-title">
          <section className="app-crash-card">
            <div className="app-crash-mark" aria-hidden="true">m</div>
            <p className="app-crash-eyebrow">midSunday · Recovery</p>
            <h1 id="app-crash-title">This screen ran into a problem</h1>
            {definition && <DiagnosticSeverityLabel severity={definition.severity} />}
            <p>{definition?.userMessage ?? "The interface could not finish rendering. Reloading midSunday may restore the screen."}</p>
            {incident && (
              <dl className="app-crash-incident">
                <div><dt>Error code</dt><dd>{incident.code}</dd></div>
                <div><dt>Report ID</dt><dd>{incident.reportId}</dd></div>
              </dl>
            )}
            <div className="app-crash-actions">
              <button type="button" onClick={() => void this.copyIncidentDetails()}>Copy error details</button>
              <button type="button" onClick={() => window.location.reload()}>Reload midSunday</button>
            </div>
            {this.state.copyStatus && <small role="status">{this.state.copyStatus}</small>}
            <small>If the problem keeps happening, open Settings → Diagnostics after the app returns. This recovery screen does not delete or reset your local data.</small>
          </section>
        </main>
      );
    }

    return this.props.children;
  }
}
