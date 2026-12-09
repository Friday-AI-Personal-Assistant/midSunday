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
  environment: {
    osName: string | null;
    osVersion: string | null;
    cpuBrand: string | null;
    architecture?: string;
    logicalProcessors?: number | null;
    physicalCores?: number | null;
    totalMemoryBytes?: number | null;
    gpu: { adapters: { name: string }[] } | null;
  } | null;
};

/** Filter and order the bounded local history without mutating its source array. */
export function filterAndSortBenchmarkHistory<T extends SearchableBenchmarkHistoryEntry>(
  entries: readonly T[],
  filter: BenchmarkHistoryFilter = {},
): T[] {
  const query = (filter.query ?? "").trim().toLocaleLowerCase();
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
      ...(entry.environment?.gpu?.adapters ?? []).map(adapter => adapter.name),
    ].join(" ").toLocaleLowerCase();
    return searchable.includes(query);
  });
  return matches.sort((a, b) => {
    if (sort === "oldest") return a.startedAtUnixSeconds - b.startedAtUnixSeconds || a.id - b.id;
    if (sort === "status") return a.status.localeCompare(b.status) ||
      b.startedAtUnixSeconds - a.startedAtUnixSeconds || b.id - a.id;
    return b.startedAtUnixSeconds - a.startedAtUnixSeconds || b.id - a.id;
  });
}
