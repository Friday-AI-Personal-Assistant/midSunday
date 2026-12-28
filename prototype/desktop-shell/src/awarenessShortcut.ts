export const AWARENESS_SHORTCUT_CHOICES = [
  { id: "ctrl-shift-a", shortcut: "CommandOrControl+Shift+A", label: "Ctrl/⌘ + Shift + A" },
  { id: "ctrl-alt-a", shortcut: "CommandOrControl+Alt+A", label: "Ctrl/⌘ + Alt + A" },
  { id: "ctrl-shift-space", shortcut: "CommandOrControl+Shift+Space", label: "Ctrl/⌘ + Shift + Space" },
  { id: "disabled", shortcut: null, label: "Disabled" }
] as const;

export type AwarenessShortcutId = typeof AWARENESS_SHORTCUT_CHOICES[number]["id"];
export const DEFAULT_AWARENESS_SHORTCUT: AwarenessShortcutId = "ctrl-shift-a";

export function normalizeAwarenessShortcutId(value: unknown): AwarenessShortcutId {
  return AWARENESS_SHORTCUT_CHOICES.some((choice) => choice.id === value)
    ? value as AwarenessShortcutId
    : DEFAULT_AWARENESS_SHORTCUT;
}

export function getAwarenessShortcutChoice(value: unknown) {
  const id = normalizeAwarenessShortcutId(value);
  return AWARENESS_SHORTCUT_CHOICES.find((choice) => choice.id === id)!;
}
