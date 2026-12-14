import { useEffect, useState } from "react";
import {
  createDiagnosticIncident,
  formatDiagnosticIncidentSummary,
  getAsyncApplicationDiagnosticCode,
  getDiagnosticErrorDefinition,
} from "./diagnosticErrors";
import { recordDiagnosticHistoryIncident } from "./diagnosticHistory";
import { DiagnosticSeverityLabel } from "./DiagnosticSeverityLabel";

type Notice = { code: string; reportId: string };

function createNotice(kind: "window-error" | "unhandled-rejection"): Notice | null {
  const code = getAsyncApplicationDiagnosticCode(kind);
  if (!code) return null;
  return createDiagnosticIncident(code, Date.now(), Math.random().toString(36).slice(2, 8));
}

/** Observes uncaught global failures without reading, displaying, or storing raw error values. */
export function AsyncApplicationErrorMonitor() {
  const [notice, setNotice] = useState<Notice | null>(null);

  useEffect(() => {
    let active = true;
    const record = (kind: "window-error" | "unhandled-rejection") => {
      const next = createNotice(kind);
      if (!next) return;
      recordDiagnosticHistoryIncident(next);
      if (active) setNotice(next);
    };
    const onError = (event: ErrorEvent) => {
      // Resource-load errors target the failed element, not the global window.
      if (event.target !== window) return;
      record("window-error");
    };
    const onUnhandledRejection = (_event: PromiseRejectionEvent) => {
      // Deliberately do not inspect the rejection reason; it may contain private data.
      record("unhandled-rejection");
    };
    window.addEventListener("error", onError);
    window.addEventListener("unhandledrejection", onUnhandledRejection);
    return () => {
      active = false;
      window.removeEventListener("error", onError);
      window.removeEventListener("unhandledrejection", onUnhandledRejection);
    };
  }, []);

  if (!notice) return null;
  const definition = getDiagnosticErrorDefinition(notice.code);
  if (!definition) return null;
  const summary = formatDiagnosticIncidentSummary(notice.code, notice.reportId);
  return (
    <section className="async-application-error" role="alert" aria-live="assertive">
      <div>
        <strong>{definition.title}</strong>
        <button type="button" className="diagnostic-finding-action" onClick={() => setNotice(null)}>Dismiss</button>
      </div>
      <p>{definition.userMessage}</p>
      <small>{notice.code} · {notice.reportId}</small>
      <DiagnosticSeverityLabel severity={definition.severity} />
      <p>{definition.recovery}</p>
      {summary && <button type="button" className="secondary-action" onClick={() => {
        void navigator.clipboard?.writeText(summary).catch(() => undefined);
      }}>Copy safe diagnostic summary</button>}
    </section>
  );
}
