import type { DiagnosticSeverity } from "./diagnosticErrors";
import { getDiagnosticSeverityLabel } from "./diagnosticSeverity";

export function DiagnosticSeverityLabel({ severity }: { severity: DiagnosticSeverity }) {
  return <small className={"diagnostic-severity-label diagnostic-severity-" + severity}>
    Severity: {getDiagnosticSeverityLabel(severity)}
  </small>;
}
