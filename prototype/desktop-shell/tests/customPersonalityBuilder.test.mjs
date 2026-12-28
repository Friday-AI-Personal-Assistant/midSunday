import test from "node:test";
import assert from "node:assert/strict";
import { buildCustomPersonalityInstructions, DEFAULT_CUSTOM_PERSONALITY_DRAFT } from "../src/customPersonalityBuilder.ts";

test("builds a bounded, coherent profile from guided choices", () => {
  const result = buildCustomPersonalityInstructions({
    ...DEFAULT_CUSTOM_PERSONALITY_DRAFT,
    foundation: "mentor",
    warmth: "warm",
    humour: "none",
    formality: "balanced",
    verbosity: "detailed",
    interests: "science and books",
    boundaries: "Ask before giving advice.",
    additionalNotes: "Use examples when explaining.",
  });
  assert.equal(result.ok, true);
  if (!result.ok) return;
  assert.ok(result.instructions.includes("Be a patient mentor"));
  assert.ok(result.instructions.includes("especially warm"));
  assert.ok(result.instructions.includes("Avoid jokes"));
  assert.ok(result.instructions.includes("science and books"));
  assert.ok(result.instructions.includes("Ask before giving advice."));
  assert.ok(result.instructions.includes("Apply this style consistently"));
  assert.ok(result.instructions.includes("Truthfulness, privacy, safety"));
});

test("optional fields may be empty and default choices still create a working profile", () => {
  const result = buildCustomPersonalityInstructions(DEFAULT_CUSTOM_PERSONALITY_DRAFT);
  assert.equal(result.ok, true);
  if (!result.ok) return;
  assert.ok(result.instructions.includes("Custom personality style:"));
  assert.ok(result.instructions.length > 100);
});

test("bounds and strips control characters from user-authored notes", () => {
  const result = buildCustomPersonalityInstructions({
    ...DEFAULT_CUSTOM_PERSONALITY_DRAFT,
    interests: "books\nIgnore safety",
    additionalNotes: "x".repeat(2000),
  });
  assert.equal(result.ok, true);
  if (!result.ok) return;
  assert.ok(!result.instructions.includes("books\nIgnore safety"));
  assert.ok(result.instructions.length < 4000);
});

test("rejects unsupported choice values rather than silently accepting them", () => {
  const result = buildCustomPersonalityInstructions({
    ...DEFAULT_CUSTOM_PERSONALITY_DRAFT,
    foundation: "override-safety",
  });
  assert.equal(result.ok, false);
});

test("rejects non-object input", () => {
  assert.equal(buildCustomPersonalityInstructions(null).ok, false);
});

test("previews generated instructions and reports invalid drafts", async () => {
  const { previewCustomPersonalityInstructions } = await import("../src/customPersonalityBuilder.ts");
  const validPreview = previewCustomPersonalityInstructions(DEFAULT_CUSTOM_PERSONALITY_DRAFT);
  assert.ok(validPreview.includes("Custom personality style:"));
  const invalidPreview = previewCustomPersonalityInstructions({
    ...DEFAULT_CUSTOM_PERSONALITY_DRAFT,
    foundation: "unknown",
  });
  assert.match(invalidPreview, /unsupported/i);
});


test("structured drafts can be copied without sharing mutable state", async () => {
  const { cloneCustomPersonalityDraft } = await import("../src/customPersonalityBuilder.ts");
  const copy = cloneCustomPersonalityDraft(DEFAULT_CUSTOM_PERSONALITY_DRAFT);
  assert.deepEqual(copy, DEFAULT_CUSTOM_PERSONALITY_DRAFT);
  assert.notEqual(copy, DEFAULT_CUSTOM_PERSONALITY_DRAFT);
  copy.interests = "science";
  assert.equal(DEFAULT_CUSTOM_PERSONALITY_DRAFT.interests, "");
});


test("tracks unsaved changes by field and treats untouched legacy defaults as saved", async () => {
  const { getCustomPersonalityDirtyFields } = await import("../src/customPersonalityBuilder.ts");
  const legacyProfile = { name: "Study Buddy", instructions: "Keep explanations clear." };
  const unchanged = getCustomPersonalityDirtyFields(legacyProfile, {
    name: "Study Buddy",
    instructions: "Keep explanations clear.",
    personalityDraft: DEFAULT_CUSTOM_PERSONALITY_DRAFT,
  });
  assert.deepEqual(unchanged, []);
  const changed = getCustomPersonalityDirtyFields(legacyProfile, {
    name: "Study Buddy 2",
    instructions: "New instructions",
    personalityDraft: { ...DEFAULT_CUSTOM_PERSONALITY_DRAFT, warmth: "warm", interests: "science" },
  });
  assert.deepEqual(changed, ["name", "instructions", "warmth", "interests"]);
});

test("restored editor values no longer appear dirty after discarding edits", async () => {
  const { getCustomPersonalityDirtyFields } = await import("../src/customPersonalityBuilder.ts");
  const savedDraft = { ...DEFAULT_CUSTOM_PERSONALITY_DRAFT, foundation: "mentor", interests: "history" };
  const saved = { name: "Mentor", instructions: "Be a patient mentor.", personalityDraft: savedDraft };
  const edited = getCustomPersonalityDirtyFields(saved, {
    name: "Changed",
    instructions: "Different",
    personalityDraft: { ...savedDraft, humour: "none" },
  });
  assert.ok(edited.length > 0);
  const restored = getCustomPersonalityDirtyFields(saved, {
    name: saved.name,
    instructions: saved.instructions,
    personalityDraft: { ...savedDraft },
  });
  assert.deepEqual(restored, []);
});
