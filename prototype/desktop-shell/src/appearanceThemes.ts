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
      .map((channel) => channel <= 0.04045 ? channel / 12.92 : ((channel + 0.055) / 1.055) ** 2);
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

export function buildCustomThemeTokens(theme: CustomTheme, mode: "light" | "dark"): Record<string, string> {
  const base = normalizeHex(theme.base) ?? "#176b45";
  const accent = normalizeHex(theme.accent) ?? base;
  const neutral = normalizeHex(theme.neutral) ?? "#53645a";
  const onAccent = getAccentTextColour(accent);
  if (mode === "light") {
    return {
      "--green": accent,
      "--green-strong": `color-mix(in srgb, ${accent} 78%, #18251d)`,
      "--app-bg": `color-mix(in srgb, ${neutral} 8%, #ffffff)`,
      "--sidebar-bg": `color-mix(in srgb, ${neutral} 16%, #ffffff)`,
      "--panel": "#ffffff",
      "--surface": `color-mix(in srgb, ${base} 4%, #ffffff)`,
      "--text-main": "#202a24",
      "--text-strong": "#26382d",
      "--muted": "#637268",
      "--soft": "#526258",
      "--line": `color-mix(in srgb, ${neutral} 24%, #ffffff)`,
      "--on-accent": onAccent,
    };
  }
  return {
    "--green": accent,
    "--green-strong": `color-mix(in srgb, ${accent} 76%, #080d0a)`,
    "--app-bg": `color-mix(in srgb, ${neutral} 18%, #090d0b)`,
    "--sidebar-bg": `color-mix(in srgb, ${neutral} 24%, #0b100d)`,
    "--panel": `color-mix(in srgb, ${neutral} 28%, #101612)`,
    "--surface": `color-mix(in srgb, ${base} 14%, #151c17)`,
    "--text-main": "#edf4ee",
    "--text-strong": "#dce8de",
    "--muted": "#9aa99e",
    "--soft": "#b5c2b8",
    "--line": `color-mix(in srgb, ${neutral} 38%, transparent)`,
    "--on-accent": onAccent,
  };
}
