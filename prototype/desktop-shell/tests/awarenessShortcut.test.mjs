import test from "node:test";
import assert from "node:assert/strict";
import {
  AWARENESS_SHORTCUT_CHOICES,
  DEFAULT_AWARENESS_SHORTCUT,
  getAwarenessShortcutChoice,
  normalizeAwarenessShortcutId
} from "../src/awarenessShortcut.ts";

test("the default Awareness shortcut is a cross-platform Ctrl/Command combination", () => {
  const choice = getAwarenessShortcutChoice(DEFAULT_AWARENESS_SHORTCUT);
  assert.equal(choice.shortcut, "CommandOrControl+Shift+A");
  assert.match(choice.label, /Ctrl\/⌘/);
});

test("each selectable shortcut has a unique id and accelerator", () => {
  const ids = AWARENESS_SHORTCUT_CHOICES.map((choice) => choice.id);
  const shortcuts = AWARENESS_SHORTCUT_CHOICES.flatMap((choice) => choice.shortcut ? [choice.shortcut] : []);
  assert.equal(new Set(ids).size, ids.length);
  assert.equal(new Set(shortcuts).size, shortcuts.length);
});

test("alternate shortcuts resolve to their documented accelerators", () => {
  assert.equal(getAwarenessShortcutChoice("ctrl-alt-a").shortcut, "CommandOrControl+Alt+A");
  assert.equal(getAwarenessShortcutChoice("ctrl-shift-space").shortcut, "CommandOrControl+Shift+Space");
});

test("disabled selection has no registered accelerator", () => {
  assert.equal(getAwarenessShortcutChoice("disabled").shortcut, null);
});

test("unknown or malformed stored values safely fall back to the default", () => {
  assert.equal(normalizeAwarenessShortcutId("not-a-shortcut"), DEFAULT_AWARENESS_SHORTCUT);
  assert.equal(normalizeAwarenessShortcutId(null), DEFAULT_AWARENESS_SHORTCUT);
  assert.equal(normalizeAwarenessShortcutId({}), DEFAULT_AWARENESS_SHORTCUT);
});
