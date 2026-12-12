/**
 * Compare benchmark summaries only when both runs represent the same complete,
 * fingerprinted model/configuration and every compared case has full repetitions.
 * This is a performance comparison, not a model-quality or compatibility verdict.
 */
export type BenchmarkComparisonMetric = {
  baseline: number;
  current: number;
  changePercent: number | null;
  baselineRange: { minimum: number; maximum: number; sampleCount: number } | null;
  currentRange: { minimum: number; maximum: number; sampleCount: number } | null;
};

export type BenchmarkComparisonCase = {
  caseId: string;
  generationDuration: BenchmarkComparisonMetric;
  firstContentLatency: BenchmarkComparisonMetric | null;
  outputRate: BenchmarkComparisonMetric | null;
  peakResidentBytes: BenchmarkComparisonMetric | null;
  peakVirtualBytes: BenchmarkComparisonMetric | null;
};

export type BenchmarkComparison = {
  comparable: boolean;
  reason: string | null;
  cases: BenchmarkComparisonCase[];
};

type MetricSummary = { sampleCount: number; minimum: number; median: number; maximum: number };
type BenchmarkGpuAdapter = { name: string; vendorId: number; deviceId: number; dedicatedVideoMemoryBytes: number; dedicatedSystemMemoryBytes: number; sharedSystemMemoryBytes: number; isSoftware: boolean };
type BenchmarkEnvironment = { osName: string | null; osVersion: string | null; architecture: string; cpuBrand: string | null; logicalProcessors: number | null; physicalCores: number | null; totalMemoryBytes: number | null; gpu: { status: string; adapters: BenchmarkGpuAdapter[] } | null };
type CaseSummary = {
  caseId: string;
  measuredRuns: number;
  generationDurationMs: MetricSummary;
  firstContentLatencyMs: MetricSummary | null;
  endToEndOutputTokensPerSecondMilli: MetricSummary | null;
  peakResidentBytes: number | null;
  peakVirtualBytes: number | null;
};
export type BenchmarkComparisonReport = {
  id: number;
  status: string;
  suiteVersion: string;
  options: { warmupRunsPerCase: number; measuredRunsPerCase: number };
  totalRuns: number;
  completedRuns: number;
  contextTokens: number;
  environment: BenchmarkEnvironment | null;
  cpuThreads: number | null;
  modelSha256: string | null;
  runtimeSha256: string | null;
  summaries: CaseSummary[];
};

function metric(
  baseline: number,
  current: number,
  baselineSummary: MetricSummary | null = null,
  currentSummary: MetricSummary | null = null,
): BenchmarkComparisonMetric {
  const range = (summary: MetricSummary | null) => summary
    ? { minimum: summary.minimum, maximum: summary.maximum, sampleCount: summary.sampleCount }
    : null;
  return {
    baseline,
    current,
    changePercent: baseline > 0 ? ((current - baseline) / baseline) * 100 : null,
    baselineRange: range(baselineSummary),
    currentRange: range(currentSummary),
  };
}

function fullMetric(value: MetricSummary | null, expectedSamples: number): value is MetricSummary {
  return value !== null && value.sampleCount === expectedSamples;
}

function validEnvironment(value: BenchmarkEnvironment | null): value is BenchmarkEnvironment {
  return value !== null &&
    typeof value.osName === "string" && value.osName.trim().length > 0 &&
    typeof value.osVersion === "string" && value.osVersion.trim().length > 0 &&
    typeof value.architecture === "string" && value.architecture.trim().length > 0 &&
    typeof value.cpuBrand === "string" && value.cpuBrand.trim().length > 0 &&
    value.logicalProcessors !== null && Number.isSafeInteger(value.logicalProcessors) && value.logicalProcessors > 0 &&
    (value.physicalCores === null || (Number.isSafeInteger(value.physicalCores) && value.physicalCores > 0)) &&
    value.totalMemoryBytes !== null && Number.isSafeInteger(value.totalMemoryBytes) && value.totalMemoryBytes > 0 &&
    value.gpu !== null && value.gpu.status === "detected" && Array.isArray(value.gpu.adapters) && value.gpu.adapters.length > 0 &&
    value.gpu.adapters.every(adapter => typeof adapter.name === "string" && adapter.name.trim().length > 0 &&
      Number.isSafeInteger(adapter.vendorId) && Number.isSafeInteger(adapter.deviceId) &&
      Number.isSafeInteger(adapter.dedicatedVideoMemoryBytes) && adapter.dedicatedVideoMemoryBytes >= 0 &&
      Number.isSafeInteger(adapter.dedicatedSystemMemoryBytes) && adapter.dedicatedSystemMemoryBytes >= 0 &&
      Number.isSafeInteger(adapter.sharedSystemMemoryBytes) && adapter.sharedSystemMemoryBytes >= 0 &&
      typeof adapter.isSoftware === "boolean");
}

function sameEnvironment(current: BenchmarkEnvironment, baseline: BenchmarkEnvironment): boolean {
  return current.osName === baseline.osName && current.osVersion === baseline.osVersion &&
    current.architecture === baseline.architecture && current.cpuBrand === baseline.cpuBrand &&
    current.logicalProcessors === baseline.logicalProcessors && current.physicalCores === baseline.physicalCores &&
    current.totalMemoryBytes === baseline.totalMemoryBytes;
}

function sameGpuInventory(current: BenchmarkEnvironment, baseline: BenchmarkEnvironment): boolean {
  if (!current.gpu || !baseline.gpu || current.gpu.adapters.length !== baseline.gpu.adapters.length) return false;
  // Adapter enumeration order can change between boots; compare sorted hardware identities instead.
  const identity = (adapter: BenchmarkGpuAdapter) => [
    adapter.name, adapter.vendorId, adapter.deviceId, adapter.dedicatedVideoMemoryBytes,
    adapter.dedicatedSystemMemoryBytes, adapter.sharedSystemMemoryBytes, adapter.isSoftware,
  ];
  const sorted = (adapters: BenchmarkGpuAdapter[]) => adapters
    .map(adapter => JSON.stringify(identity(adapter)))
    .sort();
  return JSON.stringify(sorted(current.gpu.adapters)) === JSON.stringify(sorted(baseline.gpu.adapters));
}

function notComparable(reason: string): BenchmarkComparison {
  return { comparable: false, reason, cases: [] };
}

function validMetricSummary(value: MetricSummary | null, expectedSamples: number, allowPartial: boolean): boolean {
  if (value === null) return true;
  if (!Number.isSafeInteger(value.sampleCount) || value.sampleCount < 1 ||
      value.sampleCount > expectedSamples || (!allowPartial && value.sampleCount !== expectedSamples)) {
    return false;
  }
  return Number.isSafeInteger(value.median) && Number.isSafeInteger(value.minimum) &&
    Number.isSafeInteger(value.maximum) && value.minimum >= 0 &&
    value.minimum <= value.median && value.median <= value.maximum;
}

function validReportEvidence(report: BenchmarkComparisonReport): boolean {
  const supportedCaseIds = new Set(["en-short-v1", "en-medium-v1", "en-long-v1", "ur-script-v1", "roman-urdu-v1", "code-switch-v1"]);
  if (report.suiteVersion !== "1.0.0") return false;
  const expected = report.options?.measuredRunsPerCase;
  const warmups = report.options?.warmupRunsPerCase;
  const expectedTotalRuns = Number.isInteger(expected) && Number.isInteger(warmups)
    ? 6 * (warmups + expected)
    : -1;
  if (!Number.isInteger(expected) || expected < 3 || expected > 10 ||
      !Number.isInteger(warmups) || warmups < 0 || warmups > 2 ||
      !Number.isSafeInteger(report.totalRuns) || report.totalRuns !== expectedTotalRuns ||
      !Number.isSafeInteger(report.completedRuns) || report.completedRuns !== report.totalRuns ||
      typeof report.suiteVersion !== "string" || report.suiteVersion.trim().length === 0 || report.suiteVersion.length > 32 ||
      !Number.isSafeInteger(report.contextTokens) || report.contextTokens < 1 || report.contextTokens > 1_048_576 ||
      (report.cpuThreads !== null && (!Number.isSafeInteger(report.cpuThreads) || report.cpuThreads < 0 || report.cpuThreads > 256)) ||
      !Array.isArray(report.summaries) || report.summaries.length > 6) {
    return false;
  }

  const seen = new Set<string>();
  for (const item of report.summaries) {
    if (!item || typeof item.caseId !== "string" || !supportedCaseIds.has(item.caseId) ||
        item.caseId.length > 64 || seen.has(item.caseId) ||
        !Number.isSafeInteger(item.measuredRuns) || item.measuredRuns < 1 || item.measuredRuns > expected ||
        !item.generationDurationMs ||
        !validMetricSummary(item.generationDurationMs, expected, true) ||
        item.generationDurationMs.sampleCount !== item.measuredRuns ||
        !validMetricSummary(item.firstContentLatencyMs, expected, true) ||
        !validMetricSummary(item.endToEndOutputTokensPerSecondMilli, expected, true) ||
        (item.peakResidentBytes !== null &&
          (!Number.isSafeInteger(item.peakResidentBytes) || item.peakResidentBytes < 0)) ||
        (item.peakVirtualBytes !== null &&
          (!Number.isSafeInteger(item.peakVirtualBytes) || item.peakVirtualBytes < 0))) {
      return false;
    }
    seen.add(item.caseId);
  }
  return report.status !== "completed" || seen.size === supportedCaseIds.size;
}

function compareBenchmarkReportsInternal(
  current: BenchmarkComparisonReport,
  baseline: BenchmarkComparisonReport,
  allowDifferentModels: boolean,
): BenchmarkComparison {
  if (!current.modelSha256 || !baseline.modelSha256 ||
      !/^[0-9a-f]{64}$/.test(current.modelSha256) ||
      !/^[0-9a-f]{64}$/.test(baseline.modelSha256)) {
    return notComparable("A verified model fingerprint is unavailable.");
  }
  if (allowDifferentModels
    ? current.modelSha256 === baseline.modelSha256
    : current.modelSha256 !== baseline.modelSha256) {
    return notComparable(allowDifferentModels
      ? "The model fingerprints must differ for a cross-model comparison."
      : "The model fingerprints differ.");
  }
  if (!current.runtimeSha256 || !baseline.runtimeSha256 ||
      !/^[0-9a-f]{64}$/.test(current.runtimeSha256) ||
      !/^[0-9a-f]{64}$/.test(baseline.runtimeSha256)) {
    return notComparable("A verified llama-server runtime fingerprint is unavailable.");
  }
  if (current.runtimeSha256 !== baseline.runtimeSha256) {
    return notComparable("The llama-server executable fingerprints differ.");
  }
  if (current.status !== "completed" || baseline.status !== "completed" ||
      current.totalRuns <= 0 || baseline.totalRuns <= 0 ||
      current.completedRuns !== current.totalRuns ||
      baseline.completedRuns !== baseline.totalRuns) {
    return notComparable("Both reports must be fully completed runs.");
  }
  if (!validReportEvidence(current) || !validReportEvidence(baseline)) {
    return notComparable("A report contains invalid, duplicate, or inconsistent metric evidence.");
  }
  if (current.suiteVersion !== baseline.suiteVersion) {
    return notComparable("The benchmark suite versions differ.");
  }
  if (!validEnvironment(current.environment) || !validEnvironment(baseline.environment)) {
    return notComparable("Complete OS, CPU, processor-count, and installed-memory context is unavailable in one or both reports.");
  }
  if (!sameEnvironment(current.environment, baseline.environment)) {
    return notComparable("The reported operating-system or hardware context differs; direct same-machine comparison is disabled.");
  }
  if (!sameGpuInventory(current.environment, baseline.environment)) {
    return notComparable("GPU adapter inventory differs; direct comparison is disabled.");
  }
  if (current.contextTokens !== baseline.contextTokens) {
    return notComparable("The context lengths differ.");
  }
  if (current.cpuThreads === null || baseline.cpuThreads === null) {
    return notComparable("Configured CPU-thread settings are unavailable in one or both reports.");
  }
  if (current.cpuThreads !== baseline.cpuThreads) {
    return notComparable("The configured CPU-thread settings differ.");
  }
  if (current.options.warmupRunsPerCase !== baseline.options.warmupRunsPerCase ||
      current.options.measuredRunsPerCase !== baseline.options.measuredRunsPerCase) {
    return notComparable("The warm-up or measured repetition settings differ.");
  }

  const expected = current.options.measuredRunsPerCase;
  if (!Number.isInteger(expected) || expected < 3 || expected > 10) {
    return notComparable("The measured repetition setting is invalid.");
  }

  const cases: BenchmarkComparisonCase[] = [];
  for (const item of current.summaries) {
    const previous = baseline.summaries.find(candidate => candidate.caseId === item.caseId);
    if (!previous || item.measuredRuns !== expected || previous.measuredRuns !== expected ||
        !fullMetric(item.generationDurationMs, expected) ||
        !fullMetric(previous.generationDurationMs, expected)) {
      continue;
    }
    const firstContent = fullMetric(item.firstContentLatencyMs, expected) &&
      fullMetric(previous.firstContentLatencyMs, expected)
      ? metric(previous.firstContentLatencyMs.median, item.firstContentLatencyMs.median, previous.firstContentLatencyMs, item.firstContentLatencyMs)
      : null;
    const outputRate = fullMetric(item.endToEndOutputTokensPerSecondMilli, expected) &&
      fullMetric(previous.endToEndOutputTokensPerSecondMilli, expected)
      ? metric(previous.endToEndOutputTokensPerSecondMilli.median, item.endToEndOutputTokensPerSecondMilli.median, previous.endToEndOutputTokensPerSecondMilli, item.endToEndOutputTokensPerSecondMilli)
      : null;
    const peakResident = item.peakResidentBytes !== null && previous.peakResidentBytes !== null
      ? metric(previous.peakResidentBytes, item.peakResidentBytes)
      : null;
    const peakVirtual = item.peakVirtualBytes !== null && previous.peakVirtualBytes !== null
      ? metric(previous.peakVirtualBytes, item.peakVirtualBytes)
      : null;

    cases.push({
      caseId: item.caseId,
      generationDuration: metric(previous.generationDurationMs.median, item.generationDurationMs.median, previous.generationDurationMs, item.generationDurationMs),
      firstContentLatency: firstContent,
      outputRate,
      peakResidentBytes: peakResident,
      peakVirtualBytes: peakVirtual,
    });
  }

  if (cases.length === 0) {
    return notComparable("No benchmark case has complete matching measured samples in both reports.");
  }
  return { comparable: true, reason: null, cases };
}


/** Compare repeated runs of the same exact model file. */
export function compareBenchmarkReports(
  current: BenchmarkComparisonReport,
  baseline: BenchmarkComparisonReport,
): BenchmarkComparison {
  return compareBenchmarkReportsInternal(current, baseline, false);
}

/**
 * Compare two different model files only under matching reported machine,
 * runtime, and benchmark settings. This is performance evidence, not quality
 * scoring, model-fit certification, or a universal recommendation.
 */
export function compareBenchmarkModelReports(
  current: BenchmarkComparisonReport,
  baseline: BenchmarkComparisonReport,
): BenchmarkComparison {
  return compareBenchmarkReportsInternal(current, baseline, true);
}


export type BenchmarkDirectionSummary = { currentBetter: number; baselineBetter: number; ties: number; compared: number };
export type BenchmarkComparisonOverview = { generationDuration: BenchmarkDirectionSummary; firstContentLatency: BenchmarkDirectionSummary; outputRate: BenchmarkDirectionSummary; peakResidentMemory: BenchmarkDirectionSummary; peakVirtualMemory: BenchmarkDirectionSummary };

/** Summarise metric direction without creating a weighted score or overall model winner. */
export function summarizeBenchmarkComparison(cases: BenchmarkComparisonCase[]): BenchmarkComparisonOverview {
  const summarize = (values: Array<number | null>, lowerIsBetter: boolean): BenchmarkDirectionSummary => {
    const result: BenchmarkDirectionSummary = { currentBetter: 0, baselineBetter: 0, ties: 0, compared: 0 };
    for (const change of values) {
      if (change === null || !Number.isFinite(change)) continue;
      result.compared++;
      if (change === 0) result.ties++;
      else if ((change < 0) === lowerIsBetter) result.currentBetter++;
      else result.baselineBetter++;
    }
    return result;
  };
  return {
    generationDuration: summarize(cases.map(item => item.generationDuration.changePercent), true),
    firstContentLatency: summarize(cases.map(item => item.firstContentLatency?.changePercent ?? null), true),
    outputRate: summarize(cases.map(item => item.outputRate?.changePercent ?? null), false),
    peakResidentMemory: summarize(cases.map(item => item.peakResidentBytes?.changePercent ?? null), true),
    peakVirtualMemory: summarize(cases.map(item => item.peakVirtualBytes?.changePercent ?? null), true),
  };
}
