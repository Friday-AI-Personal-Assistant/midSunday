import test from "node:test";
import assert from "node:assert/strict";
import { reassignDeletedConversationCompanion } from "../src/conversationCompanions.ts";

test("reassigns only conversations using the deleted custom character", () => {
  const original = {
    "11": "profile:study-buddy",
    "12": "girlfriend",
    "13": "profile:study-buddy",
    "14": "best-friend"
  };
  const updated = reassignDeletedConversationCompanion(original, "profile:study-buddy");
  assert.deepEqual(updated, {
    "11": "best-friend",
    "12": "girlfriend",
    "13": "best-friend",
    "14": "best-friend"
  });
  assert.equal(original["11"], "profile:study-buddy");
});

test("supports an explicit fallback and leaves unrelated mappings intact", () => {
  const original = { "21": "profile:coach", "22": "mentor" };
  assert.deepEqual(
    reassignDeletedConversationCompanion(original, "profile:coach", "professional"),
    { "21": "professional", "22": "mentor" }
  );
});

test("returns an independent map when no conversation uses the deleted character", () => {
  const original = { "31": "best-friend" };
  const updated = reassignDeletedConversationCompanion(original, "profile:missing");
  assert.deepEqual(updated, original);
  assert.notEqual(updated, original);
});

test("sets one conversation selection without mutating the existing map", async () => {
  const { setConversationCompanion } = await import("../src/conversationCompanions.ts");
  const original = { "41": "mentor" };
  const updated = setConversationCompanion(original, 42, "girlfriend");
  assert.deepEqual(updated, { "41": "mentor", "42": "girlfriend" });
  assert.deepEqual(original, { "41": "mentor" });
});

test("removes only the requested conversation selection", async () => {
  const { removeConversationCompanion } = await import("../src/conversationCompanions.ts");
  const original = { "51": "mentor", "52": "girlfriend" };
  assert.deepEqual(removeConversationCompanion(original, 51), { "52": "girlfriend" });
  assert.deepEqual(original, { "51": "mentor", "52": "girlfriend" });
});
