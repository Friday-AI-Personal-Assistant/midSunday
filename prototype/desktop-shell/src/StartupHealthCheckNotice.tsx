import { useEffect, useRef, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { DiagnosticHealthFinding } from "./DiagnosticHealthFinding";
import {
  getStartupDiagnosticFindings,
  getStartupDiagnosticsErrorMessage,
  StartupDiagnosticRequestGate,
  withStartupDiagnosticTimeout,
  type StartupDiagnosticFinding,
} from "./startupDiagnostics";

const STARTUP_DIAGNOSTIC_TIMEOUT_MS = 15_000;

export function StartupHealthCheckNotice() {
  const [findings, setFindings] = useState<StartupDiagnosticFinding[]>([]);
  const [failureMessage, setFailureMessage] = useState("");
  const [checking, setChecking] = useState(false);
  const gateRef = useRef<StartupDiagnosticRequestGate | null>(null);
  const timerRef = useRef<number | null>(null);
  if (!gateRef.current) gateRef.current = new StartupDiagnosticRequestGate();
  const requestGate = gateRef.current;

  async function runCheck() {
    const requestId = requestGate.begin();
    setChecking(true);
    try {
      const snapshot = await withStartupDiagnosticTimeout(
        invoke<unknown>("get_startup_diagnostics_snapshot"),
        STARTUP_DIAGNOSTIC_TIMEOUT_MS,
      );
      if (requestGate.isCurrent(requestId)) {
        setFindings(getStartupDiagnosticFindings(snapshot));
        setFailureMessage("");
      }
    } catch (error) {
      if (requestGate.isCurrent(requestId)) setFailureMessage(getStartupDiagnosticsErrorMessage(error));
    } finally {
      if (requestGate.isCurrent(requestId)) setChecking(false);
    }
  }

  useEffect(() => {
    timerRef.current = window.setTimeout(() => {
      timerRef.current = null;
      void runCheck();
    }, 1200);
    return () => {
      if (timerRef.current !== null) window.clearTimeout(timerRef.current);
      requestGate.invalidate();
    };
  }, []);

  function dismiss() {
    requestGate.dismiss();
    if (timerRef.current !== null) {
      window.clearTimeout(timerRef.current);
      timerRef.current = null;
    }
    setFindings([]);
    setFailureMessage("");
    setChecking(false);
  }

  const checkFailed = failureMessage.length > 0;
  if (findings.length === 0 && !checkFailed) return null;
  return <aside className="startup-health-notice" aria-label="Startup health check">
    <div className="startup-health-notice-heading">
      <strong>{checkFailed ? "Startup health check could not finish" : "midSunday found something to review"}</strong>
      <button type="button" className="secondary-action" onClick={dismiss}>Dismiss</button>
    </div>
    {checkFailed
      ? <>
        <p role="status">{failureMessage}</p>
        <button type="button" className="secondary-action" onClick={() => void runCheck()} disabled={checking}>
          {checking ? "Checking…" : "Try again"}
        </button>
      </>
      : <>
        <p>These checks ran in the background. Local chat, your files, and settings were not changed.</p>
        <ul className="startup-health-findings">
          {findings.map((finding) => <DiagnosticHealthFinding key={finding.id} title={finding.title} level="attention" message={finding.message} code={finding.code} />)}
        </ul>
        <small>Startup checks inspect the database, runtime status, selected file headers, and storage availability. They do not launch the AI engine, access the microphone, or hash large model files. Open Settings → Diagnostics for a full manual check.</small>
      </>}
  </aside>;
}
