/**
 * Shared-scale geometry for descriptive benchmark min/median/max strips.
 * These positions visualize observed samples; they are not confidence intervals.
 */
export type BenchmarkComparisonRangeInput = {
  baseline: number;
  current: number;
  baselineRange: { minimum: number; maximum: number; sampleCount: number } | null;
  currentRange: { minimum: number; maximum: number; sampleCount: number } | null;
};

export type BenchmarkComparisonRangeRow = {
  minimum: number;
  median: number;
  maximum: number;
  sampleCount: number;
  startPercent: number;
  medianPercent: number;
  endPercent: number;
};

export type BenchmarkComparisonRange = {
  scaleMinimum: number;
  scaleMaximum: number;
  baseline: BenchmarkComparisonRangeRow;
  current: BenchmarkComparisonRangeRow;
};

function validRange(value: BenchmarkComparisonRangeInput["baselineRange"], median: number): value is NonNullable<BenchmarkComparisonRangeInput["baselineRange"]> {
  return value !== null && typeof value === "object" &&
    Number.isFinite(value.minimum) && Number.isFinite(value.maximum) && Number.isFinite(median) &&
    Number.isSafeInteger(value.sampleCount) && value.sampleCount > 0 &&
    value.minimum >= 0 && value.minimum <= median && median <= value.maximum;
}

/** Calculate two comparable observed ranges against one shared axis. */
export function getBenchmarkComparisonRange(input: BenchmarkComparisonRangeInput): BenchmarkComparisonRange | null {
  if (!validRange(input.baselineRange, input.baseline) || !validRange(input.currentRange, input.current)) return null;
  const scaleMinimum = Math.min(input.baselineRange.minimum, input.currentRange.minimum);
  const scaleMaximum = Math.max(input.baselineRange.maximum, input.currentRange.maximum);
  const span = scaleMaximum - scaleMinimum;
  const position = (value: number) => span === 0 ? 50 : Math.max(0, Math.min(100, ((value - scaleMinimum) / span) * 100));
  const row = (range: NonNullable<BenchmarkComparisonRangeInput["baselineRange"]>, median: number): BenchmarkComparisonRangeRow => ({
    minimum: range.minimum,
    median,
    maximum: range.maximum,
    sampleCount: range.sampleCount,
    startPercent: position(range.minimum),
    medianPercent: position(median),
    endPercent: position(range.maximum),
  });
  return {
    scaleMinimum,
    scaleMaximum,
    baseline: row(input.baselineRange, input.baseline),
    current: row(input.currentRange, input.current),
  };
}
