import { compareBenchmarkModelReports, compareBenchmarkReports, type BenchmarkComparisonReport } from "./benchmarkComparison.ts";

export type BenchmarkHistorySort = "newest" | "oldest" | "status";
export type BenchmarkHistoryFilter = {
  query?: string;
  status?: "all" | "completed" | "cancelled" | "failed";
  sort?: BenchmarkHistorySort;
};
export type SearchableBenchmarkHistoryEntry = {
  id: number;
  status: string;
  suiteVersion: string;
  startedAtUnixSeconds: number;
  modelSha256: string | null;
  runtimeSha256?: string | null;
  modelFileSizeBytes?: number | null;
  cpuThreads?: number | null;
  contextTokens?: number;
  totalRuns?: number;
  completedRuns?: number;
  options?: { warmupRunsPerCase: number; measuredRunsPerCase: number };
  summaries?: { caseId: string; measuredRuns: number; generationDurationMs?: { sampleCount: number; minimum: number; median: number; maximum: number }; firstContentLatencyMs?: { sampleCount: number; minimum: number; median: number; maximum: number } | null; endToEndOutputTokensPerSecondMilli?: { sampleCount: number; minimum: number; median: number; maximum: number } | null; peakResidentBytes?: number | null; peakVirtualBytes?: number | null; samplesWithoutTokenUsage?: number }[];
  environment: {
    osName: string | null;
    osVersion: string | null;
    cpuBrand: string | null;
    architecture?: string;
    logicalProcessors?: number | null;
    physicalCores?: number | null;
    totalMemoryBytes?: number | null;
    gpu: { status?: string; adapters: { name: string; vendorId?: number; deviceId?: number; isSoftware?: boolean; dedicatedVideoMemoryBytes?: number; dedicatedSystemMemoryBytes?: number; sharedSystemMemoryBytes?: number; memoryBudget?: { status?: string; nodeIndex?: number; local?: { budgetBytes: number; currentUsageBytes?: number; availableForReservationBytes?: number; currentReservationBytes?: number } | null; nonLocal?: { budgetBytes: number; currentUsageBytes?: number; availableForReservationBytes?: number; currentReservationBytes?: number } | null; localErrorCode?: number | null; nonLocalErrorCode?: number | null } }[] } | null;
  } | null;
};

/** A report needs both exact SHA-256 identities before it can participate in comparison. */
export function hasBenchmarkHistoryComparisonIdentity(entry: SearchableBenchmarkHistoryEntry): boolean {
  return typeof entry.modelSha256 === "string" && /^[0-9a-f]{64}$/.test(entry.modelSha256) &&
    typeof entry.runtimeSha256 === "string" && /^[0-9a-f]{64}$/.test(entry.runtimeSha256);
}

/** The comparison gate mirrors the exact, stable six-case suite supported by Rust. */
const SUPPORTED_BENCHMARK_CASE_IDS = new Set([
  "en-short-v1",
  "en-medium-v1",
  "en-long-v1",
  "ur-script-v1",
  "roman-urdu-v1",
  "code-switch-v1",
]);

/** Legacy or malformed rows remain visible but cannot be comparison candidates. */
function hasCompleteBenchmarkHistoryEvidence(entry: SearchableBenchmarkHistoryEntry): boolean {
  if (!Array.isArray(entry.summaries) || entry.summaries.length !== SUPPORTED_BENCHMARK_CASE_IDS.size) return false;
  const caseIds = entry.summaries.map(summary => summary.caseId);
  return new Set(caseIds).size === SUPPORTED_BENCHMARK_CASE_IDS.size &&
    caseIds.every(caseId => SUPPORTED_BENCHMARK_CASE_IDS.has(caseId));
}

export type BenchmarkHistoryComparisonEligibility<T> = {
  candidates: T[];
  selectedReportReason: string | null;
  exclusionReasons: { reason: string; count: number }[];
};

/** Explain why saved reports are or are not eligible as a baseline for one report. */
export function getBenchmarkHistoryComparisonEligibility<T extends SearchableBenchmarkHistoryEntry>(
  entries: readonly T[],
  currentId: number,
): BenchmarkHistoryComparisonEligibility<T> {
  const current = entries.find(entry => entry.id === currentId);
  if (!current) return { candidates: [], selectedReportReason: "The selected report is no longer in saved history.", exclusionReasons: [] };
  if (current.status !== "completed") return { candidates: [], selectedReportReason: "The selected report did not complete.", exclusionReasons: [] };
  if (!hasCompleteBenchmarkHistoryEvidence(current)) return { candidates: [], selectedReportReason: "The selected report does not contain all six supported case summaries.", exclusionReasons: [] };
  if (!hasBenchmarkHistoryComparisonIdentity(current)) return { candidates: [], selectedReportReason: "Verified model and runtime fingerprints are unavailable for the selected report.", exclusionReasons: [] };

  const candidates: T[] = [];
  const reasons = new Map<string, number>();
  const exclude = (reason: string) => reasons.set(reason, (reasons.get(reason) ?? 0) + 1);
  for (const entry of entries) {
    if (entry.id === currentId) continue;
    if (entry.status !== "completed") { exclude("Report did not complete."); continue; }
    if (!hasCompleteBenchmarkHistoryEvidence(entry)) { exclude("Report does not contain all six supported case summaries."); continue; }
    if (!hasBenchmarkHistoryComparisonIdentity(entry)) { exclude("Verified model or runtime fingerprint is unavailable."); continue; }
    if (entry.runtimeSha256 !== current.runtimeSha256) { exclude("llama-server executable fingerprints differ."); continue; }
    const currentReport = current as unknown as BenchmarkComparisonReport;
    const candidateReport = entry as unknown as BenchmarkComparisonReport;
    const comparison = current.modelSha256 === entry.modelSha256
      ? compareBenchmarkReports(currentReport, candidateReport)
      : compareBenchmarkModelReports(currentReport, candidateReport);
    if (!comparison.comparable) { exclude(comparison.reason ?? "The reports do not meet comparison requirements."); continue; }
    candidates.push(entry);
  }
  candidates.sort((left, right) => right.startedAtUnixSeconds - left.startedAtUnixSeconds || right.id - left.id);
  return {
    candidates,
    selectedReportReason: null,
    exclusionReasons: [...reasons].map(([reason, count]) => ({ reason, count })).sort((a, b) => b.count - a.count || a.reason.localeCompare(b.reason)),
  };
}

/** Return only reports that the authoritative comparison engine accepts, newest-first. */
export function getBenchmarkHistoryComparisonCandidates<T extends SearchableBenchmarkHistoryEntry>(
  entries: readonly T[],
  currentId: number,
): T[] {
  return getBenchmarkHistoryComparisonEligibility(entries, currentId).candidates;
}




/** Filter and order the bounded local history without mutating its source array. */
export function filterAndSortBenchmarkHistory<T extends SearchableBenchmarkHistoryEntry>(
  entries: readonly T[],
  filter: BenchmarkHistoryFilter = {},
): T[] {
  const query = (filter.query ?? "").trim().toLowerCase();
  const status = filter.status ?? "all";
  const sort = filter.sort ?? "newest";
  const matches = entries.filter(entry => {
    if (status !== "all" && entry.status !== status) return false;
    if (!query) return true;
    const searchable = [
      entry.status, entry.suiteVersion, entry.modelSha256 ?? "", entry.runtimeSha256 ?? "",
      entry.environment?.osName ?? "", entry.environment?.osVersion ?? "",
      entry.environment?.cpuBrand ?? "", entry.environment?.architecture ?? "",
      entry.environment?.logicalProcessors?.toString() ?? "",
      entry.environment?.physicalCores?.toString() ?? "",
      entry.environment?.totalMemoryBytes?.toString() ?? "",
      entry.modelFileSizeBytes?.toString() ?? "", entry.cpuThreads?.toString() ?? "",
      entry.contextTokens?.toString() ?? "", entry.totalRuns?.toString() ?? "", entry.completedRuns?.toString() ?? "",
      entry.options?.warmupRunsPerCase.toString() ?? "", entry.options?.measuredRunsPerCase.toString() ?? "",
      ...(entry.summaries ?? []).flatMap(summary => [summary.caseId, summary.measuredRuns.toString(),
        summary.generationDurationMs ? `generation ${summary.generationDurationMs.sampleCount} ${summary.generationDurationMs.minimum} ${summary.generationDurationMs.median} ${summary.generationDurationMs.maximum}` : "",
        summary.firstContentLatencyMs ? `first content ${summary.firstContentLatencyMs.sampleCount} ${summary.firstContentLatencyMs.minimum} ${summary.firstContentLatencyMs.median} ${summary.firstContentLatencyMs.maximum}` : "",
        summary.endToEndOutputTokensPerSecondMilli ? `output rate ${summary.endToEndOutputTokensPerSecondMilli.sampleCount} ${summary.endToEndOutputTokensPerSecondMilli.minimum} ${summary.endToEndOutputTokensPerSecondMilli.median} ${summary.endToEndOutputTokensPerSecondMilli.maximum}` : "",
        summary.peakResidentBytes?.toString() ?? "", summary.peakVirtualBytes?.toString() ?? "", summary.samplesWithoutTokenUsage?.toString() ?? ""]),
      entry.environment?.gpu?.status ?? "",
      ...(entry.environment?.gpu?.adapters ?? []).flatMap(adapter => [adapter.name, adapter.isSoftware === undefined ? "" : adapter.isSoftware ? "software" : "hardware",
        adapter.memoryBudget?.status ?? "", adapter.memoryBudget?.nodeIndex?.toString() ?? "",
        adapter.memoryBudget?.local?.currentUsageBytes?.toString() ?? "", adapter.memoryBudget?.local?.availableForReservationBytes?.toString() ?? "",
        adapter.memoryBudget?.local?.currentReservationBytes?.toString() ?? "", adapter.memoryBudget?.localErrorCode?.toString() ?? "",
        adapter.memoryBudget?.nonLocal?.currentUsageBytes?.toString() ?? "", adapter.memoryBudget?.nonLocal?.availableForReservationBytes?.toString() ?? "",
        adapter.memoryBudget?.nonLocal?.currentReservationBytes?.toString() ?? "", adapter.memoryBudget?.nonLocalErrorCode?.toString() ?? "",
        adapter.vendorId?.toString() ?? "", adapter.deviceId?.toString() ?? "",
        adapter.dedicatedVideoMemoryBytes?.toString() ?? "", adapter.dedicatedSystemMemoryBytes?.toString() ?? "",
        adapter.sharedSystemMemoryBytes?.toString() ?? "", adapter.memoryBudget?.local?.budgetBytes?.toString() ?? "",
        adapter.memoryBudget?.nonLocal?.budgetBytes?.toString() ?? ""]),
    ].join(" ").toLowerCase();
    const queryTerms = query.split(/\s+/).filter(Boolean);
    return queryTerms.every(term => searchable.includes(term));
  });
  return matches.sort((a, b) => {
    if (sort === "oldest") return a.startedAtUnixSeconds - b.startedAtUnixSeconds || a.id - b.id;
    if (sort === "status") return a.status.localeCompare(b.status) ||
      b.startedAtUnixSeconds - a.startedAtUnixSeconds || b.id - a.id;
    return b.startedAtUnixSeconds - a.startedAtUnixSeconds || b.id - a.id;
  });
}


/** Keep saved comparison selections valid when history is refreshed or changed. */
export function reconcileBenchmarkComparisonSelections<T extends SearchableBenchmarkHistoryEntry>(
  entries: readonly T[],
  selections: Readonly<Record<number, number>>,
): Record<number, number> {
  const reconciled: Record<number, number> = {};
  for (const [currentIdText, baselineId] of Object.entries(selections)) {
    const currentId = Number(currentIdText);
    if (!Number.isSafeInteger(currentId) || !Number.isSafeInteger(baselineId) || baselineId <= 0) continue;
    const eligibility = getBenchmarkHistoryComparisonEligibility(entries, currentId);
    if (eligibility.candidates.some(candidate => candidate.id === baselineId)) reconciled[currentId] = baselineId;
  }
  return reconciled;
}
