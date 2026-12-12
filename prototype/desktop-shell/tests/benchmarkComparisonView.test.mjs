import test from "node:test";
import assert from "node:assert/strict";
import { getBenchmarkComparisonRange } from "../src/benchmarkComparisonView.ts";

function input(overrides = {}) {
  return {
    baseline: 100, current: 80,
    baselineRange: { minimum: 90, maximum: 110, sampleCount: 3 },
    currentRange: { minimum: 70, maximum: 90, sampleCount: 3 },
    ...overrides,
  };
}

test("places baseline and current observed ranges on one shared scale", () => {
  const result = getBenchmarkComparisonRange(input());
  assert.equal(result.scaleMinimum, 70);
  assert.equal(result.scaleMaximum, 110);
  assert.deepEqual(result.baseline, { minimum: 90, median: 100, maximum: 110, sampleCount: 3, startPercent: 50, medianPercent: 75, endPercent: 100 });
  assert.deepEqual(result.current, { minimum: 70, median: 80, maximum: 90, sampleCount: 3, startPercent: 0, medianPercent: 25, endPercent: 50 });
});

test("centres identical zero-width observations without dividing by zero", () => {
  const result = getBenchmarkComparisonRange(input({ baseline: 5, current: 5, baselineRange: { minimum: 5, maximum: 5, sampleCount: 3 }, currentRange: { minimum: 5, maximum: 5, sampleCount: 3 } }));
  assert.equal(result.scaleMinimum, 5);
  assert.equal(result.scaleMaximum, 5);
  assert.equal(result.baseline.startPercent, 50);
  assert.equal(result.baseline.medianPercent, 50);
  assert.equal(result.current.endPercent, 50);
});

test("keeps overlapping distributions on the same scale", () => {
  const result = getBenchmarkComparisonRange(input({ baselineRange: { minimum: 10, maximum: 30, sampleCount: 3 }, currentRange: { minimum: 20, maximum: 40, sampleCount: 3 }, baseline: 20, current: 30 }));
  assert.equal(result.baseline.startPercent, 0);
  assert.equal(result.baseline.endPercent, 66.66666666666666);
  assert.equal(result.current.startPercent, 33.33333333333333);
  assert.equal(result.current.endPercent, 100);
});

test("supports a zero minimum and a single-point range beside a wider range", () => {
  const result = getBenchmarkComparisonRange(input({ baseline: 0, current: 5, baselineRange: { minimum: 0, maximum: 0, sampleCount: 3 }, currentRange: { minimum: 0, maximum: 10, sampleCount: 3 } }));
  assert.equal(result.scaleMinimum, 0);
  assert.equal(result.scaleMaximum, 10);
  assert.equal(result.baseline.startPercent, 0);
  assert.equal(result.baseline.endPercent, 0);
  assert.equal(result.current.medianPercent, 50);
});

test("does not draw strips when either range or its median is invalid", () => {
  const invalidRanges = [
    null,
    undefined,
    { minimum: 10, maximum: 5, sampleCount: 3 },
    { minimum: 10, maximum: 20, sampleCount: 0 },
    { minimum: 10, maximum: 20, sampleCount: 1.5 },
    { minimum: 10, maximum: 20, sampleCount: Number.MAX_SAFE_INTEGER + 1 },
    { minimum: -1, maximum: 20, sampleCount: 3 },
    { minimum: 10, maximum: Number.POSITIVE_INFINITY, sampleCount: 3 },
    { minimum: 10, maximum: 20, sampleCount: 3.0, extra: true },
  ];
  for (const invalid of invalidRanges) {
    assert.equal(getBenchmarkComparisonRange(input({ baselineRange: invalid })), null);
    assert.equal(getBenchmarkComparisonRange(input({ currentRange: invalid })), null);
  }
  assert.equal(getBenchmarkComparisonRange(input({ baseline: Number.NaN })), null);
  assert.equal(getBenchmarkComparisonRange(input({ current: 5 })), null);
  assert.equal(getBenchmarkComparisonRange(input({ baseline: 89 })), null);
  assert.equal(getBenchmarkComparisonRange(input({ current: 91 })), null);
});
