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


test("accepts every supported built-in personality", async () => {
  const { resolveConversationCompanion } = await import("../src/conversationCompanions.ts");
  for (const personality of ["best-friend", "girlfriend", "boyfriend", "mentor", "professional", "custom"]) {
    assert.equal(resolveConversationCompanion(personality, []), personality);
  }
});

test("restores only custom profiles that still exist", async () => {
  const { resolveConversationCompanion } = await import("../src/conversationCompanions.ts");
  assert.equal(resolveConversationCompanion("profile:study-buddy", ["study-buddy"]), "profile:study-buddy");
  assert.equal(resolveConversationCompanion("profile:deleted-profile", ["study-buddy"]), "best-friend");
});

test("falls back safely for unknown, malformed, and non-string stored selections", async () => {
  const { resolveConversationCompanion } = await import("../src/conversationCompanions.ts");
  assert.equal(resolveConversationCompanion("administrator", []), "best-friend");
  assert.equal(resolveConversationCompanion("profile:", ["study-buddy"]), "best-friend");
  assert.equal(resolveConversationCompanion(null, []), "best-friend");
  assert.equal(resolveConversationCompanion(42, [], "mentor"), "mentor");
});

test("does not accept an unavailable custom profile as the fallback", async () => {
  const { resolveConversationCompanion } = await import("../src/conversationCompanions.ts");
  assert.equal(resolveConversationCompanion("unknown", [], "profile:missing"), "best-friend");
});


test("publishes a companion map only when local persistence succeeds", async () => {
  const { persistConversationCompanionMap } = await import("../src/conversationCompanions.ts");
  const next = { "61": "girlfriend" };
  assert.equal(persistConversationCompanionMap(next, () => true), next);
  assert.equal(persistConversationCompanionMap(next, () => false), null);
});

test("passes the exact candidate map to the persistence operation", async () => {
  const { persistConversationCompanionMap } = await import("../src/conversationCompanions.ts");
  const next = { "71": "mentor" };
  let persisted = null;
  const result = persistConversationCompanionMap(next, (value) => { persisted = value; return true; });
  assert.equal(persisted, next);
  assert.equal(result, next);
});


test("reconciles every saved selection and removes mappings for deleted conversations", async () => {
  const { reconcileConversationCompanionMap } = await import("../src/conversationCompanions.ts");
  const original = {
    "81": "girlfriend",
    "82": "profile:missing",
    "83": "profile:available",
    "84": "unknown",
    "999": "mentor"
  };
  const reconciled = reconcileConversationCompanionMap(original, [81, 82, 83, 84], ["available"]);
  assert.deepEqual(reconciled, {
    "81": "girlfriend",
    "82": "best-friend",
    "83": "profile:available",
    "84": "best-friend"
  });
  assert.deepEqual(original, {
    "81": "girlfriend",
    "82": "profile:missing",
    "83": "profile:available",
    "84": "unknown",
    "999": "mentor"
  });
});

test("reconciles malformed selections and safely handles an empty conversation list", async () => {
  const { reconcileConversationCompanionMap } = await import("../src/conversationCompanions.ts");
  assert.deepEqual(
    reconcileConversationCompanionMap({ "91": "", "92": "mentor" }, [91], []),
    { "91": "best-friend" }
  );
  assert.deepEqual(reconcileConversationCompanionMap({ "91": "girlfriend" }, [], []), {});
});
