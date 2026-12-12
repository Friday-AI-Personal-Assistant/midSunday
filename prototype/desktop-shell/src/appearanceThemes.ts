export type CustomTheme = {
  id: string;
  name: string;
  base: string;
  accent: string;
  neutral: string;
};

export const MAX_CUSTOM_THEMES = 12;
export const CUSTOM_THEME_STORAGE_KEY = "midsunday-custom-themes-v1";

export const CUSTOM_THEME_TOKEN_NAMES = [
  "--green", "--green-strong", "--app-bg", "--sidebar-bg", "--panel",
  "--surface", "--text-main", "--text-strong", "--muted", "--soft",
  "--line", "--on-accent",
] as const;

export function normalizeHex(value: string): string | null {
  const trimmed = value.trim();
  const expanded = /^#[0-9a-fA-F]{3}$/.test(trimmed)
    ? "#" + trimmed.slice(1).split("").map((part) => part + part).join("")
    : trimmed;
  return /^#[0-9a-fA-F]{6}$/.test(expanded) ? expanded.toLowerCase() : null;
}

export function parseCustomThemes(raw: string | null): CustomTheme[] {
  if (!raw) return [];
  try {
    const parsed: unknown = JSON.parse(raw);
    if (!Array.isArray(parsed)) return [];
    const themes: CustomTheme[] = [];
    const ids = new Set<string>();
    for (const item of parsed) {
      if (!item || typeof item !== "object") continue;
      const value = item as Record<string, unknown>;
      const id = typeof value.id === "string" ? value.id : "";
      const name = typeof value.name === "string" ? value.name.trim() : "";
      const base = typeof value.base === "string" ? normalizeHex(value.base) : null;
      const accent = typeof value.accent === "string" ? normalizeHex(value.accent) : null;
      const neutral = typeof value.neutral === "string" ? normalizeHex(value.neutral) : null;
      if (!/^custom-[a-z0-9-]{1,48}$/.test(id) || ids.has(id)) continue;
      if (name.length < 2 || name.length > 32 || !base || !accent || !neutral) continue;
      themes.push({ id, name, base, accent, neutral });
      ids.add(id);
      if (themes.length >= MAX_CUSTOM_THEMES) break;
    }
    return themes;
  } catch {
    return [];
  }
}

export function validateCustomTheme(
  name: string,
  base: string,
  accent: string,
  neutral: string,
  existing: CustomTheme[],
  editingId: string | null = null,
): string | null {
  const cleanName = name.trim();
  if (cleanName.length < 2 || cleanName.length > 32) return "Theme name must be between 2 and 32 characters.";
  if (!normalizeHex(base) || !normalizeHex(accent) || !normalizeHex(neutral)) return "Choose valid colours before saving.";
  if (existing.some((theme) => theme.id !== editingId && theme.name.toLocaleLowerCase() === cleanName.toLocaleLowerCase())) {
    return "A custom theme with that name already exists.";
  }
  if (!editingId && existing.length >= MAX_CUSTOM_THEMES) return `You can save up to ${MAX_CUSTOM_THEMES} custom themes. Delete one before creating another.`;
  return null;
}

function contrastRatio(first: string, second: string): number {
  const luminance = (hex: string) => {
    const rgb = normalizeHex(hex)!;
    const channels = [1, 3, 5].map((offset) => parseInt(rgb.slice(offset, offset + 2), 16) / 255)
      .map((channel) => channel <= 0.04045 ? channel / 12.92 : ((channel + 0.055) / 1.055) ** 2.4);
    return 0.2126 * channels[0] + 0.7152 * channels[1] + 0.0722 * channels[2];
  };
  const a = luminance(first);
  const b = luminance(second);
  return (Math.max(a, b) + 0.05) / (Math.min(a, b) + 0.05);
}

export function getAccentTextColour(accent: string): "#ffffff" | "#111111" {
  const safe = normalizeHex(accent) ?? "#176b45";
  return contrastRatio(safe, "#ffffff") >= contrastRatio(safe, "#111111") ? "#ffffff" : "#111111";
}

export function hasAccessibleAccentText(accent: string): boolean {
  const safe = normalizeHex(accent);
  if (!safe) return false;
  const white = contrastRatio(safe, "#ffffff");
  const dark = contrastRatio(safe, "#111111");
  return Math.max(white, dark) >= 4.5;
}

export type ThemeContrastCheck = { foreground: string; background: string; ratio: number; passes: boolean };

/** Audit the text/background combinations represented by the theme preview. */
export function auditCustomThemeContrast(tokens: Record<string, string>): ThemeContrastCheck[] {
  const pairs: [string, string][] = [
    ["--text-main", "--app-bg"], ["--text-main", "--sidebar-bg"],
    ["--text-main", "--panel"], ["--text-main", "--surface"],
    ["--text-strong", "--app-bg"], ["--muted", "--app-bg"],
    ["--muted", "--panel"], ["--soft", "--surface"],
  ];
  return pairs.map(([foreground, background]) => {
    const first = normalizeHex(tokens[foreground] ?? "");
    const second = normalizeHex(tokens[background] ?? "");
    const ratio = first && second ? contrastRatio(first, second) : 0;
    return { foreground, background, ratio, passes: ratio >= 4.5 };
  });
}

function mixHex(foreground: string, background: string, foregroundShare: number): string {
  const first = normalizeHex(foreground)!;
  const second = normalizeHex(background)!;
  const share = Math.max(0, Math.min(1, foregroundShare));
  const channels = [1, 3, 5].map((offset) => {
    const a = parseInt(first.slice(offset, offset + 2), 16);
    const b = parseInt(second.slice(offset, offset + 2), 16);
    return Math.round(a * share + b * (1 - share)).toString(16).padStart(2, "0");
  });
  return "#" + channels.join("");
}

export function buildCustomThemeTokens(theme: CustomTheme, mode: "light" | "dark"): Record<string, string> {
  const base = normalizeHex(theme.base) ?? "#176b45";
  const accent = normalizeHex(theme.accent) ?? base;
  const neutral = normalizeHex(theme.neutral) ?? "#53645a";
  const onAccent = getAccentTextColour(accent);
  if (mode === "light") {
    return {
      "--green": accent,
      "--green-strong": mixHex(accent, "#18251d", 0.78),
      "--app-bg": mixHex(neutral, "#ffffff", 0.08),
      "--sidebar-bg": mixHex(neutral, "#ffffff", 0.16),
      "--panel": "#ffffff",
      "--surface": mixHex(base, "#ffffff", 0.04),
      "--text-main": "#202a24",
      "--text-strong": "#26382d",
      "--muted": "#637268",
      "--soft": "#526258",
      "--line": mixHex(neutral, "#ffffff", 0.24),
      "--on-accent": onAccent,
    };
  }
  return {
    "--green": accent,
    "--green-strong": mixHex(accent, "#080d0a", 0.76),
    "--app-bg": mixHex(neutral, "#090d0b", 0.18),
    "--sidebar-bg": mixHex(neutral, "#0b100d", 0.24),
    "--panel": mixHex(neutral, "#101612", 0.28),
    "--surface": mixHex(base, "#151c17", 0.14),
    "--text-main": "#edf4ee",
    "--text-strong": "#dce8de",
    "--muted": "#9aa99e",
    "--soft": "#b5c2b8",
    "--line": mixHex(neutral, "#090d0b", 0.38),
    "--on-accent": onAccent,
  };
}

export type CustomThemeImportResult = { themes: CustomTheme[]; error: string | null };
export function exportCustomThemes(themes: CustomTheme[]): string {
  return JSON.stringify({ format: "midsunday-custom-themes", version: 1, themes }, null, 2);
}
export function parseCustomThemeImport(raw: string): CustomThemeImportResult {
  if (raw.length > 65536) return { themes: [], error: "Theme file is too large (maximum 64 KB)." };
  try {
    const parsed: unknown = JSON.parse(raw);
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) return { themes: [], error: "This is not a midSunday theme file." };
    const value = parsed as Record<string, unknown>;
    if (value.format !== "midsunday-custom-themes" || value.version !== 1 || !Array.isArray(value.themes)) return { themes: [], error: "Unsupported theme file format or version." };
    if (value.themes.length < 1 || value.themes.length > MAX_CUSTOM_THEMES) return { themes: [], error: `A theme file must contain between 1 and ${MAX_CUSTOM_THEMES} themes.` };
    const imported = parseCustomThemes(JSON.stringify(value.themes));
    if (imported.length !== value.themes.length) return { themes: [], error: "The file contains invalid or duplicate theme entries." };
    return { themes: imported, error: null };
  } catch { return { themes: [], error: "The theme file could not be read as valid JSON." }; }
}
export function mergeImportedCustomThemes(existing: CustomTheme[], incoming: CustomTheme[]): { themes: CustomTheme[]; imported: number; skipped: number } {
  const themes = [...existing], names = new Set(existing.map((theme) => theme.name.toLocaleLowerCase())), ids = new Set(existing.map((theme) => theme.id));
  let imported = 0, skipped = 0;
  for (const theme of incoming) {
    if (themes.length >= MAX_CUSTOM_THEMES || names.has(theme.name.toLocaleLowerCase())) { skipped++; continue; }
    let id = theme.id;
    if (ids.has(id)) { let suffix = 1; do { id = `custom-import-${suffix++}`; } while (ids.has(id)); }
    themes.push({ ...theme, id }); ids.add(id); names.add(theme.name.toLocaleLowerCase()); imported++;
  }
  return { themes, imported, skipped };
}
