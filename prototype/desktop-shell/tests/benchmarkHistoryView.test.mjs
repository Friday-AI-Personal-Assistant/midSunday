import test from "node:test";
import assert from "node:assert/strict";
import { filterAndSortBenchmarkHistory, getBenchmarkHistoryComparisonCandidates, getBenchmarkHistoryComparisonEligibility, hasBenchmarkHistoryComparisonIdentity, reconcileBenchmarkComparisonSelections } from "../src/benchmarkHistoryView.ts";

const rows = [
  { id: 1, status: "completed", suiteVersion: "1.0.0", startedAtUnixSeconds: 100, modelSha256: "a".repeat(64), modelFileSizeBytes: 8589934592, cpuThreads: 13, contextTokens: 4096, totalRuns: 24, completedRuns: 24, options: { warmupRunsPerCase: 1, measuredRunsPerCase: 3 }, summaries: [{ caseId: "en-long-v1", measuredRuns: 3, generationDurationMs: { sampleCount: 3, minimum: 900, median: 1200, maximum: 1500 }, firstContentLatencyMs: { sampleCount: 3, minimum: 180, median: 250, maximum: 320 }, endToEndOutputTokensPerSecondMilli: { sampleCount: 3, minimum: 12000, median: 14500, maximum: 16000 }, peakResidentBytes: 2147483648, peakVirtualBytes: 4294967296, samplesWithoutTokenUsage: 1 }], environment: { osName: "Windows", osVersion: "11", architecture: "x86_64", cpuBrand: "Ryzen 5", logicalProcessors: 8, physicalCores: 4, totalMemoryBytes: 17179869184, gpu: { status: "detected", adapters: [{ name: "Radeon RX 6600", vendorId: 4098, deviceId: 29631, dedicatedVideoMemoryBytes: 8589934592, dedicatedSystemMemoryBytes: 0, sharedSystemMemoryBytes: 8589934592, isSoftware: false, memoryBudget: { status: "available", nodeIndex: 0, local: { budgetBytes: 7516192768, currentUsageBytes: 3221225472, availableForReservationBytes: 4294967296, currentReservationBytes: 0 }, nonLocal: null, localErrorCode: null, nonLocalErrorCode: null } }] } } },
  { id: 2, status: "cancelled", suiteVersion: "1.0.0", startedAtUnixSeconds: 300, modelSha256: "b".repeat(64), environment: { osName: "Linux", osVersion: "6.8", cpuBrand: "Intel Core i5", gpu: null } },
  { id: 3, status: "completed", suiteVersion: "2.0.0", startedAtUnixSeconds: 200, modelSha256: null, runtimeSha256: "c".repeat(64), environment: null },
  { id: 4, status: "failed", suiteVersion: "1.0.0", startedAtUnixSeconds: 400, modelSha256: "d".repeat(64), runtimeSha256: null, environment: { osName: "Windows", osVersion: "10", architecture: "x86_64", cpuBrand: "Intel Core i7", logicalProcessors: 8, physicalCores: 4, totalMemoryBytes: 17179869184, gpu: null } },
];

test("newest-first is the default and does not mutate the input", () => {
  const original = rows.map(row => row.id);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows).map(row => row.id), [4, 2, 3, 1]);
  assert.deepEqual(rows.map(row => row.id), original);
});
test("oldest-first sorts by timestamp with a stable id tie-breaker", () => {
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { sort: "oldest" }).map(row => row.id), [1, 3, 2, 4]);
});
test("status filter includes completed, cancelled and failed reports", () => {
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { status: "completed" }).map(row => row.id), [3, 1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { status: "cancelled" }).map(row => row.id), [2]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { status: "failed" }).map(row => row.id), [4]);
});
test("search is case-insensitive across CPU, GPU, OS, suite, architecture, memory and fingerprints", () => {
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "RADEON" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "linux" }).map(row => row.id), [2]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "2.0.0" }).map(row => row.id), [3]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "bbbb" }).map(row => row.id), [2]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "x86_64" }).map(row => row.id), [4, 1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "17179869184" }).map(row => row.id), [4, 1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "cccc" }).map(row => row.id), [3]);
});
test("search includes model size, CPU threads, context, case IDs, metrics and detailed GPU inventory", () => {
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "8589934592" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "13" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "4096" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "en-long-v1" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "generation 1200" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "4098" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "7516192768" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "24" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "3" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "900" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "16000" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "4294967296" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "3221225472" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "available" }).map(row => row.id), [1]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "hardware" }).map(row => row.id), [1]);
});

test("search and status filters compose and empty results stay empty", () => {
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "windows", status: "cancelled" }), []);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: " ", status: "all" }).map(row => row.id), [4, 2, 3, 1]);
});
test("status sorting groups statuses and then keeps newest reports first", () => {
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { sort: "status" }).map(row => row.id), [2, 3, 1, 4]);
});

test("comparison candidates require completed reports and matching verified model/runtime fingerprints", () => {
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates(rows, 1), []);
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates(rows, 3), []);
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates(rows, 2), []);
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates(rows, 4), []);

  const runtime = "9".repeat(64);
  const caseIds = ["en-short-v1", "en-medium-v1", "en-long-v1", "ur-script-v1", "roman-urdu-v1", "code-switch-v1"];
  const completeSummaries = caseIds.map(caseId => ({ ...rows[0].summaries[0], caseId }));
  const current = { ...rows[0], runtimeSha256: runtime, summaries: completeSummaries };
  const eligibleRows = [
    current,
    { ...rows[0], id: 5, status: "completed", modelSha256: "e".repeat(64), runtimeSha256: runtime, summaries: completeSummaries, startedAtUnixSeconds: 500 },
    { ...rows[0], id: 6, status: "completed", modelSha256: "f".repeat(64), runtimeSha256: runtime, summaries: completeSummaries, startedAtUnixSeconds: 400 },
    { ...rows[0], id: 7, status: "completed", modelSha256: "7".repeat(64), runtimeSha256: "8".repeat(64), summaries: completeSummaries, startedAtUnixSeconds: 600 },
    { ...rows[0], id: 8, status: "completed", modelSha256: "not-a-fingerprint", runtimeSha256: runtime, summaries: completeSummaries },
    { ...rows[0], id: 9, status: "completed", modelSha256: "a".repeat(64), runtimeSha256: null, summaries: completeSummaries },
    { ...rows[0], id: 10, status: "failed", modelSha256: "a".repeat(64), runtimeSha256: runtime, summaries: completeSummaries },
    { ...rows[0], id: 12, status: "completed", modelSha256: "c".repeat(64), runtimeSha256: runtime,
      summaries: [...completeSummaries.slice(0, 5), { ...completeSummaries[5], caseId: "roman-urdu-v1" }] },
    { ...rows[0], id: 13, status: "completed", modelSha256: "d".repeat(64), runtimeSha256: runtime,
      summaries: [...completeSummaries.slice(0, 5), { ...completeSummaries[5], caseId: "unsupported-case-v1" }] },
    { ...rows[0], id: 14, status: "completed", modelSha256: "1".repeat(64), runtimeSha256: runtime, contextTokens: 8192, summaries: completeSummaries },
    { ...rows[0], id: 15, status: "completed", modelSha256: "2".repeat(64), runtimeSha256: runtime, cpuThreads: 12, summaries: completeSummaries },
    { ...rows[0], id: 16, status: "completed", modelSha256: "3".repeat(64), runtimeSha256: runtime,
      environment: { ...rows[0].environment, cpuBrand: "Different CPU" }, summaries: completeSummaries },
    { ...rows[0], id: 17, status: "completed", modelSha256: current.modelSha256, runtimeSha256: runtime,
      summaries: completeSummaries, startedAtUnixSeconds: 300 },
  ];
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates(eligibleRows, 1).map(row => row.id), [5, 6, 17]);
  const eligibility = getBenchmarkHistoryComparisonEligibility(eligibleRows, 1);
  assert.deepEqual(eligibility.candidates.map(row => row.id), [5, 6, 17]);
  assert.deepEqual(reconcileBenchmarkComparisonSelections(eligibleRows, { 1: 5, 5: 1, 10: 1, 99: 5 }), { 1: 5, 5: 1 });
  assert.deepEqual(reconcileBenchmarkComparisonSelections(eligibleRows.filter(row => row.id !== 5), { 1: 5, 5: 1 }), {});
  assert.deepEqual(reconcileBenchmarkComparisonSelections(eligibleRows, { 1: 7, 10: 1, 99: 5 }), {});
  assert.equal(eligibility.selectedReportReason, null);
  assert.equal(eligibility.exclusionReasons.reduce((sum, item) => sum + item.count, 0), eligibleRows.length - 4);
  assert.ok(eligibility.exclusionReasons.some(item => item.reason === "Report did not complete."));
  assert.ok(eligibility.exclusionReasons.some(item => item.reason === "llama-server executable fingerprints differ."));
  assert.ok(eligibility.exclusionReasons.some(item => item.reason.includes("context") || item.reason.includes("CPU-thread") || item.reason.includes("hardware context")));
  assert.match(getBenchmarkHistoryComparisonEligibility([{ ...current, summaries: [] }], 1).selectedReportReason ?? "", /six supported case summaries/);
  const duplicateCaseCurrent = { ...current, summaries: [...completeSummaries.slice(0, 5), { ...completeSummaries[5], caseId: "roman-urdu-v1" }] };
  const unknownCaseCurrent = { ...current, summaries: [...completeSummaries.slice(0, 5), { ...completeSummaries[5], caseId: "unsupported-case-v1" }] };
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates([duplicateCaseCurrent, ...eligibleRows.slice(1)], 1), []);
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates([unknownCaseCurrent, ...eligibleRows.slice(1)], 1), []);
  const legacyWithoutEvidence = { ...rows[0], id: 11, status: "completed", runtimeSha256: runtime, summaries: [] };
  const withLegacy = [...eligibleRows, legacyWithoutEvidence];
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates(withLegacy, 1).map(row => row.id), [5, 6, 17]);
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates([legacyWithoutEvidence, ...eligibleRows], 11), []);
  assert.equal(hasBenchmarkHistoryComparisonIdentity(current), true);
  assert.equal(hasBenchmarkHistoryComparisonIdentity({ ...current, runtimeSha256: null }), false);
  assert.equal(hasBenchmarkHistoryComparisonIdentity({ ...current, modelSha256: "A".repeat(64) }), false);
  assert.deepEqual(getBenchmarkHistoryComparisonCandidates(
    [{ ...current, status: "failed" }, ...eligibleRows.slice(1)], 1,
  ), []);
});
