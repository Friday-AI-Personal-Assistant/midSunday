import test from "node:test";
import assert from "node:assert/strict";
import { isCurrentAsyncRequest } from "../src/asyncRequestGuard.ts";

test("only the latest mounted request may publish an async result", () => {
  assert.equal(isCurrentAsyncRequest(4, 4), true);
  assert.equal(isCurrentAsyncRequest(3, 4), false);
  assert.equal(isCurrentAsyncRequest(4, 5), false);
});

test("unmounted and invalid request identifiers cannot publish results", () => {
  assert.equal(isCurrentAsyncRequest(4, 4, false), false);
  assert.equal(isCurrentAsyncRequest(0, 0), false);
  assert.equal(isCurrentAsyncRequest(-1, 1), false);
  assert.equal(isCurrentAsyncRequest(1.5, 1.5), false);
});
