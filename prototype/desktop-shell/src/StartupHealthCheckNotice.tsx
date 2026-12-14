import { useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { DiagnosticHealthFinding } from "./DiagnosticHealthFinding";
import { getStartupDiagnosticFindings, type StartupDiagnosticFinding } from "./startupDiagnostics";

export function StartupHealthCheckNotice() {
  const [findings, setFindings] = useState<StartupDiagnosticFinding[]>([]);
  const [checkFailed, setCheckFailed] = useState(false);

  useEffect(() => {
    let active = true;
    const timer = window.setTimeout(() => {
      void invoke<unknown>("get_startup_diagnostics_snapshot")
        .then((snapshot) => {
          if (active) setFindings(getStartupDiagnosticFindings(snapshot));
        })
        .catch(() => {
          if (active) setCheckFailed(true);
        });
    }, 1200);
    return () => {
      active = false;
      window.clearTimeout(timer);
    };
  }, []);

  if (findings.length === 0 && !checkFailed) return null;
  return <aside className="startup-health-notice" aria-label="Startup health check">
    <div className="startup-health-notice-heading">
      <strong>{checkFailed ? "Startup health check could not finish" : "midSunday found something to review"}</strong>
      <button type="button" className="secondary-action" onClick={() => { setFindings([]); setCheckFailed(false); }}>Dismiss</button>
    </div>
    {checkFailed
      ? <p>The check could not complete. Open Settings → Diagnostics to run a full check manually. midSunday startup will continue normally.</p>
      : <>
        <p>These checks ran in the background. Local chat, your files, and settings were not changed.</p>
        <ul className="startup-health-findings">
          {findings.map((finding) => <DiagnosticHealthFinding key={finding.id} title={finding.title} level="attention" message={finding.message} code={finding.code} />)}
        </ul>
        <small>Startup checks inspect the database, runtime status, selected file headers, and storage availability. They do not launch the AI engine, access the microphone, or hash large model files. Open Settings → Diagnostics for a full manual check.</small>
      </>}
  </aside>;
}
