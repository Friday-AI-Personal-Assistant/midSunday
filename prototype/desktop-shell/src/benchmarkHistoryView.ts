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
  summaries?: { caseId: string; measuredRuns: number; generationDurationMs?: { sampleCount: number; median: number }; firstContentLatencyMs?: { sampleCount: number; median: number } | null; endToEndOutputTokensPerSecondMilli?: { sampleCount: number; median: number } | null; peakResidentBytes?: number | null }[];
  environment: {
    osName: string | null;
    osVersion: string | null;
    cpuBrand: string | null;
    architecture?: string;
    logicalProcessors?: number | null;
    physicalCores?: number | null;
    totalMemoryBytes?: number | null;
    gpu: { adapters: { name: string; vendorId?: number; deviceId?: number; dedicatedVideoMemoryBytes?: number; dedicatedSystemMemoryBytes?: number; sharedSystemMemoryBytes?: number; memoryBudget?: { local?: { budgetBytes: number } | null; nonLocal?: { budgetBytes: number } | null } }[] } | null;
  } | null;
};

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
      entry.contextTokens?.toString() ?? "",
      ...(entry.summaries ?? []).flatMap(summary => [summary.caseId, summary.measuredRuns.toString(),
        summary.generationDurationMs ? `generation ${summary.generationDurationMs.median}` : "",
        summary.firstContentLatencyMs ? `first content ${summary.firstContentLatencyMs.median}` : "",
        summary.endToEndOutputTokensPerSecondMilli ? `output rate ${summary.endToEndOutputTokensPerSecondMilli.median}` : "",
        summary.peakResidentBytes?.toString() ?? ""]),
      ...(entry.environment?.gpu?.adapters ?? []).flatMap(adapter => [adapter.name,
        adapter.vendorId?.toString() ?? "", adapter.deviceId?.toString() ?? "",
        adapter.dedicatedVideoMemoryBytes?.toString() ?? "", adapter.dedicatedSystemMemoryBytes?.toString() ?? "",
        adapter.sharedSystemMemoryBytes?.toString() ?? "", adapter.memoryBudget?.local?.budgetBytes?.toString() ?? "",
        adapter.memoryBudget?.nonLocal?.budgetBytes?.toString() ?? ""]),
    ].join(" ").toLowerCase();
    return searchable.includes(query);
  });
  return matches.sort((a, b) => {
    if (sort === "oldest") return a.startedAtUnixSeconds - b.startedAtUnixSeconds || a.id - b.id;
    if (sort === "status") return a.status.localeCompare(b.status) ||
      b.startedAtUnixSeconds - a.startedAtUnixSeconds || b.id - a.id;
    return b.startedAtUnixSeconds - a.startedAtUnixSeconds || b.id - a.id;
  });
}
