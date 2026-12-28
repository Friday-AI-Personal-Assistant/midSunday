import type { DiagnosticSeverity } from "./diagnosticErrors";

export function getDiagnosticSeverityLabel(severity: DiagnosticSeverity): string {
  switch (severity) {
    case "info": return "Informational";
    case "warning": return "Warning";
    case "error": return "Error";
    case "critical": return "Critical";
  }
}
