import test from "node:test";
import assert from "node:assert/strict";
import { compareBenchmarkModelReports, compareBenchmarkReports, summarizeBenchmarkComparison } from "../src/benchmarkComparison.ts";

const fingerprint = "a".repeat(64);
const environment = { osName: "Windows", osVersion: "11", architecture: "x86_64", cpuBrand: "Example CPU", logicalProcessors: 8, physicalCores: 4, totalMemoryBytes: 16 * 1024 * 1024 * 1024, gpu: { status: "detected", adapters: [{ name: "Example GPU", vendorId: 4318, deviceId: 1234, dedicatedVideoMemoryBytes: 8 * 1024 ** 3, dedicatedSystemMemoryBytes: 0, sharedSystemMemoryBytes: 8 * 1024 ** 3, isSoftware: false }] } };
function summary(overrides = {}) {
  return {
    caseId: "en-short-v1",
    measuredRuns: 3,
    generationDurationMs: { sampleCount: 3, minimum: 90, median: 100, maximum: 110 },
    firstContentLatencyMs: { sampleCount: 3, minimum: 15, median: 20, maximum: 25 },
    endToEndOutputTokensPerSecondMilli: { sampleCount: 3, minimum: 9000, median: 10000, maximum: 11000 },
    peakResidentBytes: 500,
    peakVirtualBytes: 1000,
    ...overrides,
  };
}
const suiteCaseIds = ["en-short-v1", "en-medium-v1", "en-long-v1", "ur-script-v1", "roman-urdu-v1", "code-switch-v1"];
function report(overrides = {}) {
  const { preserveSummaries = false, ...values } = overrides;
  const supplied = values.summaries ?? [summary()];
  const summaries = preserveSummaries ? supplied : suiteCaseIds.map(caseId =>
    supplied.find(item => item.caseId === caseId) ?? summary({ caseId }));
  return {
    id: 1, status: "completed", suiteVersion: "1.0.0",
    options: { warmupRunsPerCase: 1, measuredRunsPerCase: 3 },
    totalRuns: 24, completedRuns: 24, contextTokens: 2048, environment, cpuThreads: 4,
    modelSha256: fingerprint, runtimeSha256: "b".repeat(64), ...values, summaries,
  };
}

test("compares complete reports for the same model and exact benchmark configuration", () => {
  const current = report({ summaries: [summary({
    generationDurationMs: { sampleCount: 3, minimum: 110, median: 120, maximum: 130 },
    firstContentLatencyMs: { sampleCount: 3, minimum: 20, median: 25, maximum: 30 },
    endToEndOutputTokensPerSecondMilli: { sampleCount: 3, minimum: 10000, median: 12000, maximum: 13000 },
    peakResidentBytes: 600,
    peakVirtualBytes: 1200,
  })] });
  const result = compareBenchmarkReports(current, report());
  assert.equal(result.comparable, true);
  assert.equal(result.cases.length, 6);
  assert.equal(result.cases[0].generationDuration.changePercent, 20);
  assert.deepEqual(result.cases[0].generationDuration.baselineRange, { minimum: 90, maximum: 110, sampleCount: 3 });
  assert.deepEqual(result.cases[0].generationDuration.currentRange, { minimum: 110, maximum: 130, sampleCount: 3 });
  assert.equal(result.cases[0].firstContentLatency.changePercent, 25);
  assert.deepEqual(result.cases[0].firstContentLatency.baselineRange, { minimum: 15, maximum: 25, sampleCount: 3 });
  assert.deepEqual(result.cases[0].firstContentLatency.currentRange, { minimum: 20, maximum: 30, sampleCount: 3 });
  assert.equal(result.cases[0].outputRate.changePercent, 20);
  assert.deepEqual(result.cases[0].outputRate.baselineRange, { minimum: 9000, maximum: 11000, sampleCount: 3 });
  assert.deepEqual(result.cases[0].outputRate.currentRange, { minimum: 10000, maximum: 13000, sampleCount: 3 });
  assert.equal(result.cases[0].peakResidentBytes.changePercent, 20);
  assert.equal(result.cases[0].peakResidentBytes.baselineRange, null);
  assert.equal(result.cases[0].peakResidentBytes.currentRange, null);
  assert.equal(result.cases[0].peakVirtualBytes.changePercent, 20);
  assert.equal(result.cases[0].peakVirtualBytes.baseline, 1000);
  assert.equal(result.cases[0].peakVirtualBytes.current, 1200);
});

test("refuses comparisons without verified model fingerprints or across models", () => {
  assert.match(compareBenchmarkReports(report({ modelSha256: null }), report()).reason, /fingerprint/);
  assert.match(compareBenchmarkReports(report({ modelSha256: "b".repeat(64) }), report()).reason, /fingerprints differ/);
  assert.match(compareBenchmarkReports(report({ modelSha256: "invalid" }), report()).reason, /fingerprint/);
});

test("requires matching verified llama-server executable fingerprints", () => {
  assert.match(compareBenchmarkReports(report({ runtimeSha256: null }), report()).reason, /runtime fingerprint is unavailable/);
  assert.match(compareBenchmarkReports(report({ runtimeSha256: "invalid" }), report()).reason, /runtime fingerprint is unavailable/);
  assert.match(compareBenchmarkReports(report({ runtimeSha256: "c".repeat(64) }), report()).reason, /executable fingerprints differ/);
});

test("refuses cancelled, incomplete, or partial reports", () => {
  assert.match(compareBenchmarkReports(report({ status: "cancelled" }), report()).reason, /fully completed/);
  assert.match(compareBenchmarkReports(report({ completedRuns: 23 }), report()).reason, /fully completed/);
  assert.match(compareBenchmarkReports(report({ completedRuns: 24.5 }), report()).reason, /fully completed/);
  assert.match(compareBenchmarkReports(report(), report({ totalRuns: 24, completedRuns: 23 })).reason, /fully completed/);
});

test("rejects unsupported suite versions and refuses different context or repetition settings", () => {
  assert.match(compareBenchmarkReports(report({ suiteVersion: "2.0.0" }), report()).reason, /invalid, duplicate, or inconsistent/);
  assert.match(compareBenchmarkReports(report({ contextTokens: 4096 }), report()).reason, /context lengths/);
  assert.match(compareBenchmarkReports(report({ options: { warmupRunsPerCase: 0, measuredRunsPerCase: 3 }, totalRuns: 18, completedRuns: 18 }), report()).reason, /repetition settings/);
});

test("refuses direct comparisons when the operating-system or hardware context differs", () => {
  const changed = [
    { ...environment, osName: "Linux" }, { ...environment, osVersion: "10" },
    { ...environment, architecture: "aarch64" }, { ...environment, cpuBrand: "Different CPU" },
    { ...environment, logicalProcessors: 16 }, { ...environment, physicalCores: 8 },
    { ...environment, totalMemoryBytes: 32 * 1024 * 1024 * 1024 },
    { ...environment, gpu: { ...environment.gpu, adapters: [{ ...environment.gpu.adapters[0], deviceId: 9999 }] } },
  ];
  for (const candidate of changed) {
    const result = compareBenchmarkReports(report({ environment: candidate }), report());
    assert.equal(result.comparable, false);
    assert.match(result.reason, /hardware context differs|GPU adapter inventory differs/);
  }
});

test("rejects completed reports with inconsistent run counts or invalid comparison metadata", () => {
  const invalidReports = [
    { totalRuns: 23, completedRuns: 23 },
    { totalRuns: 25, completedRuns: 25 },
    { totalRuns: 24.5, completedRuns: 24.5 },
    { totalRuns: Number.MAX_SAFE_INTEGER + 1, completedRuns: Number.MAX_SAFE_INTEGER + 1 },
    { contextTokens: 0 },
    { contextTokens: 1_048_577 },
    { contextTokens: Number.MAX_SAFE_INTEGER + 1 },
    { cpuThreads: -1 },
    { cpuThreads: 257 },
    { cpuThreads: 1.5 },
    { suiteVersion: "" },
    { suiteVersion: "x".repeat(33) },
  ];
  for (const overrides of invalidReports) {
    const result = compareBenchmarkReports(report(overrides), report());
    assert.equal(result.comparable, false);
    assert.match(result.reason, /invalid, duplicate, or inconsistent/);
  }
  assert.equal(compareBenchmarkReports(report({ cpuThreads: 0 }), report({ cpuThreads: 0 })).comparable, true);
});

test("refuses comparisons when machine context is missing or incomplete", () => {
  assert.match(compareBenchmarkReports(report({ environment: null }), report()).reason, /context is unavailable/);
  assert.match(compareBenchmarkReports(report({ environment: { ...environment, cpuBrand: null } }), report()).reason, /context is unavailable/);
  assert.match(compareBenchmarkReports(report({ environment: { ...environment, gpu: null } }), report()).reason, /context is unavailable/);
  assert.equal(compareBenchmarkReports(report(), report()).comparable, true);
});

test("refuses comparisons when GPU inventory is unavailable or adapter identity differs", () => {
  assert.match(compareBenchmarkReports(report({ environment: { ...environment, gpu: null } }), report()).reason, /context is unavailable/);
  const changed = { ...environment, gpu: { ...environment.gpu, adapters: [{ ...environment.gpu.adapters[0], vendorId: 9999 }] } };
  assert.match(compareBenchmarkReports(report({ environment: changed }), report()).reason, /GPU adapter inventory differs/);
  const changedDedicatedSystem = { ...environment, gpu: { ...environment.gpu, adapters: [{ ...environment.gpu.adapters[0], dedicatedSystemMemoryBytes: 1024 }] } };
  assert.match(compareBenchmarkReports(report({ environment: changedDedicatedSystem }), report()).reason, /GPU adapter inventory differs/);
  const changedShared = { ...environment, gpu: { ...environment.gpu, adapters: [{ ...environment.gpu.adapters[0], sharedSystemMemoryBytes: 1024 }] } };
  assert.match(compareBenchmarkReports(report({ environment: changedShared }), report()).reason, /GPU adapter inventory differs/);
});

test("GPU adapter enumeration order does not make identical hardware incomparable", () => {
  const second = { name: "Second GPU", vendorId: 1234, deviceId: 5678, dedicatedVideoMemoryBytes: 4 * 1024 ** 3, dedicatedSystemMemoryBytes: 0, sharedSystemMemoryBytes: 4 * 1024 ** 3, isSoftware: false };
  const first = environment.gpu.adapters[0];
  const baselineEnvironment = { ...environment, gpu: { status: "detected", adapters: [first, second] } };
  const currentEnvironment = { ...environment, gpu: { status: "detected", adapters: [second, first] } };
  assert.equal(compareBenchmarkReports(report({ environment: currentEnvironment }), report({ environment: baselineEnvironment })).comparable, true);
});

test("refuses comparisons when configured CPU-thread settings differ or are unavailable", () => {
  assert.match(compareBenchmarkReports(report({ cpuThreads: 8 }), report()).reason, /CPU-thread settings differ/);
  assert.match(compareBenchmarkReports(report({ cpuThreads: null }), report()).reason, /unavailable/);
  assert.equal(compareBenchmarkReports(report({ cpuThreads: 0 }), report({ cpuThreads: 0 })).comparable, true);
});

test("compares only cases with the full configured measured sample count", () => {
  const partial = summary({ measuredRuns: 2, generationDurationMs: { sampleCount: 2, minimum: 90, median: 100, maximum: 110 } });
  const result = compareBenchmarkReports(report({ summaries: [partial] }), report());
  assert.equal(result.comparable, true);
  assert.equal(result.cases.length, 5);
  assert.equal(result.cases.some(item => item.caseId === "en-short-v1"), false);
});

test("skips incomplete cases while retaining cases with full measured samples", () => {
  const partial = summary({
    measuredRuns: 2,
    generationDurationMs: { sampleCount: 2, minimum: 90, median: 100, maximum: 110 },
  });
  const complete = summary({ caseId: "en-long-v1" });
  const baselineComplete = summary({ caseId: "en-long-v1" });
  const current = report({ summaries: [partial, complete] });
  const baseline = report({ summaries: [summary(), baselineComplete] });
  const result = compareBenchmarkReports(current, baseline);
  assert.equal(result.comparable, true);
  assert.deepEqual(result.cases.map(item => item.caseId), suiteCaseIds.filter(caseId => caseId !== "en-short-v1"));
});

test("does not compare optional metrics when either run lacks complete observations", () => {
  const current = report({ summaries: [summary({
    firstContentLatencyMs: { sampleCount: 2, minimum: 15, median: 20, maximum: 25 },
    endToEndOutputTokensPerSecondMilli: null,
    peakResidentBytes: null,
    peakVirtualBytes: null,
  })] });
  const result = compareBenchmarkReports(current, report());
  assert.equal(result.comparable, true);
  assert.equal(result.cases[0].firstContentLatency, null);
  assert.equal(result.cases[0].outputRate, null);
  assert.equal(result.cases[0].peakResidentBytes, null);
  assert.equal(result.cases[0].peakVirtualBytes, null);
});

test("a zero baseline remains comparable but has no fabricated percentage", () => {
  const baseline = report({ summaries: [summary({ generationDurationMs: { sampleCount: 3, minimum: 0, median: 0, maximum: 0 } })] });
  const result = compareBenchmarkReports(report(), baseline);
  assert.equal(result.comparable, true);
  assert.equal(result.cases[0].generationDuration.changePercent, null);
});

test("rejects duplicate case identifiers instead of comparing ambiguous evidence", () => {
  const duplicate = summary({ caseId: "en-short-v1" });
  const result = compareBenchmarkReports(report({ summaries: [summary(), duplicate], preserveSummaries: true }), report());
  assert.equal(result.comparable, false);
  assert.match(result.reason, /invalid, duplicate, or inconsistent/);
});

test("rejects non-finite, negative, or internally inconsistent metric summaries", () => {
  const cases = [
    summary({ generationDurationMs: { sampleCount: 3, minimum: 10, median: Number.NaN, maximum: 30 } }),
    summary({ generationDurationMs: { sampleCount: 3, minimum: 30, median: 20, maximum: 10 } }),
    summary({ firstContentLatencyMs: { sampleCount: 3, minimum: -1, median: 2, maximum: 3 } }),
    summary({ generationDurationMs: { sampleCount: 3, minimum: 10.5, median: 20, maximum: 30 } }),
    summary({ generationDurationMs: { sampleCount: 3, minimum: 10, median: 20.5, maximum: 30 } }),
    summary({ generationDurationMs: { sampleCount: 3, minimum: 10, median: 20, maximum: Number.MAX_SAFE_INTEGER + 1 } }),
    summary({ peakResidentBytes: -1 }),
    summary({ peakVirtualBytes: -1 }),
    summary({ peakVirtualBytes: 1000.5 }),
    summary({ peakVirtualBytes: Number.MAX_SAFE_INTEGER + 1 }),
    summary({ endToEndOutputTokensPerSecondMilli: { sampleCount: 4, minimum: 1, median: 2, maximum: 3 } }),
  ];
  for (const invalid of cases) {
    const result = compareBenchmarkReports(report({ summaries: [invalid] }), report());
    assert.equal(result.comparable, false);
    assert.match(result.reason, /invalid, duplicate, or inconsistent/);
  }
});

test("allows genuinely partial optional metric samples but never compares them", () => {
  const partial = summary({
    firstContentLatencyMs: { sampleCount: 2, minimum: 15, median: 20, maximum: 25 },
  });
  const result = compareBenchmarkReports(report({ summaries: [partial] }), report());
  assert.equal(result.comparable, true);
  assert.equal(result.cases[0].firstContentLatency, null);
});


test("compares different model files only under the same reported machine and runtime configuration", () => {
  const fasterModel = report({
    modelSha256: "c".repeat(64),
    summaries: [summary({
      generationDurationMs: { sampleCount: 3, minimum: 70, median: 80, maximum: 90 },
      firstContentLatencyMs: { sampleCount: 3, minimum: 10, median: 15, maximum: 20 },
      endToEndOutputTokensPerSecondMilli: { sampleCount: 3, minimum: 12000, median: 12500, maximum: 13000 },
      peakResidentBytes: 700,
    })],
  });
  const result = compareBenchmarkModelReports(fasterModel, report());
  assert.equal(result.comparable, true);
  assert.equal(result.cases.length, 6);
  assert.equal(result.cases[0].generationDuration.changePercent, -20);
  assert.equal(result.cases[0].outputRate.changePercent, 25);
  assert.equal(result.cases[0].peakResidentBytes.changePercent, 40);
});

test("cross-model comparisons reject identical or unavailable model identities", () => {
  assert.match(compareBenchmarkModelReports(report(), report()).reason, /must differ/);
  assert.match(compareBenchmarkModelReports(report({ modelSha256: null }), report()).reason, /fingerprint/);
  assert.match(compareBenchmarkModelReports(report({ modelSha256: "invalid" }), report()).reason, /fingerprint/);
});

test("cross-model comparisons retain all same-machine, runtime, and benchmark gates", () => {
  const otherModel = report({ modelSha256: "e".repeat(64) });
  const cases = [
    [report({ runtimeSha256: "d".repeat(64), modelSha256: "c".repeat(64) }), /executable fingerprints differ/],
    [report({ environment: { ...environment, totalMemoryBytes: 32 * 1024 ** 3 }, modelSha256: "c".repeat(64) }), /hardware context differs/],
    [report({ cpuThreads: 8, modelSha256: "c".repeat(64) }), /CPU-thread settings differ/],
    [report({ contextTokens: 4096, modelSha256: "c".repeat(64) }), /context lengths differ/],
    [report({ suiteVersion: "2.0.0", modelSha256: "c".repeat(64) }), /invalid, duplicate, or inconsistent/],
    [report({ status: "cancelled", modelSha256: "c".repeat(64) }), /fully completed/],
  ];
  for (const [candidate, expected] of cases) {
    assert.match(compareBenchmarkModelReports(candidate, otherModel).reason, expected);
  }
  const partialCase = report({ summaries: [summary({
    measuredRuns: 2,
    generationDurationMs: { sampleCount: 2, minimum: 1, median: 2, maximum: 3 },
  })], modelSha256: "c".repeat(64) });
  const partialResult = compareBenchmarkModelReports(partialCase, otherModel);
  assert.equal(partialResult.comparable, true);
  assert.equal(partialResult.cases.length, 5);
  assert.equal(partialResult.cases.some(item => item.caseId === "en-short-v1"), false);
});

test("cross-model comparisons still reject malformed metric evidence", () => {
  const malformed = report({
    modelSha256: "c".repeat(64),
    summaries: [summary({ generationDurationMs: { sampleCount: 3, minimum: 30, median: 20, maximum: 10 } })],
  });
  assert.match(compareBenchmarkModelReports(malformed, report()).reason, /invalid, duplicate, or inconsistent/);
});


test("summarises cross-model metric directions independently without inventing an overall winner", () => {
  const cases = [
    { caseId: "a", generationDuration: { baseline: 100, current: 80, changePercent: -20 }, firstContentLatency: { baseline: 20, current: 15, changePercent: -25 }, outputRate: { baseline: 10, current: 12, changePercent: 20 }, peakResidentBytes: { baseline: 500, current: 600, changePercent: 20 }, peakVirtualBytes: { baseline: 1000, current: 1200, changePercent: 20 } },
    { caseId: "b", generationDuration: { baseline: 100, current: 120, changePercent: 20 }, firstContentLatency: { baseline: 20, current: 25, changePercent: 25 }, outputRate: { baseline: 10, current: 8, changePercent: -20 }, peakResidentBytes: null, peakVirtualBytes: null },
    { caseId: "c", generationDuration: { baseline: 100, current: 100, changePercent: 0 }, firstContentLatency: null, outputRate: null, peakResidentBytes: { baseline: 500, current: 500, changePercent: 0 }, peakVirtualBytes: { baseline: 1000, current: 1000, changePercent: 0 } },
    { caseId: "d", generationDuration: { baseline: 0, current: 10, changePercent: null }, firstContentLatency: null, outputRate: null, peakResidentBytes: null, peakVirtualBytes: null },
  ];
  const result = summarizeBenchmarkComparison(cases);
  assert.deepEqual(result.generationDuration, { currentBetter: 1, baselineBetter: 1, ties: 1, compared: 3 });
  assert.deepEqual(result.firstContentLatency, { currentBetter: 1, baselineBetter: 1, ties: 0, compared: 2 });
  assert.deepEqual(result.outputRate, { currentBetter: 1, baselineBetter: 1, ties: 0, compared: 2 });
  assert.deepEqual(result.peakResidentMemory, { currentBetter: 0, baselineBetter: 1, ties: 1, compared: 2 });
  assert.deepEqual(result.peakVirtualMemory, { currentBetter: 0, baselineBetter: 1, ties: 1, compared: 2 });
});


test("rejects unsupported suite versions and case identifiers", () => {
  assert.match(compareBenchmarkReports(report({ suiteVersion: "9.9.9" }), report()).reason, /invalid, duplicate, or inconsistent/);
  const unknownCase = report({ summaries: [summary({ caseId: "invented-case-v1" })], preserveSummaries: true });
  assert.match(compareBenchmarkReports(unknownCase, report()).reason, /invalid, duplicate, or inconsistent/);
});

test("rejects completed reports that omit any supported benchmark case", () => {
  const incomplete = report({ summaries: suiteCaseIds.slice(0, 5).map(caseId => summary({ caseId })), preserveSummaries: true });
  assert.match(compareBenchmarkReports(incomplete, report()).reason, /invalid, duplicate, or inconsistent/);
});
