import test from "node:test";
import assert from "node:assert/strict";
import { filterAndSortBenchmarkHistory } from "../src/benchmarkHistoryView.ts";

const rows = [
  { id: 1, status: "completed", suiteVersion: "1.0.0", startedAtUnixSeconds: 100, modelSha256: "a".repeat(64), environment: { osName: "Windows", osVersion: "11", cpuBrand: "Ryzen 5", gpu: { adapters: [{ name: "Radeon RX 6600" }] } } },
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
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "x86_64" }).map(row => row.id), [4]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "17179869184" }).map(row => row.id), [4]);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "cccc" }).map(row => row.id), [3]);
});
test("search and status filters compose and empty results stay empty", () => {
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: "windows", status: "cancelled" }), []);
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { query: " ", status: "all" }).map(row => row.id), [4, 2, 3, 1]);
});
test("status sorting groups statuses and then keeps newest reports first", () => {
  assert.deepEqual(filterAndSortBenchmarkHistory(rows, { sort: "status" }).map(row => row.id), [2, 3, 1, 4]);
});
