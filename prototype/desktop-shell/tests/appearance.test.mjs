import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

const css = readFileSync(new URL("../src/styles.css", import.meta.url), "utf8");
const app = readFileSync(new URL("../src/App.tsx", import.meta.url), "utf8");

test("appearance semantic aliases resolve through the active theme tokens", () => {
  const root = css.match(/:root\s*\{([^}]*)\}/)?.[1] ?? "";
  const aliases = {
    "--border-subtle": "var(--line)",
    "--border-color": "var(--line)",
    "--surface-muted": "var(--surface-subtle)",
    "--text-muted": "var(--muted)",
    "--text-primary": "var(--text-strong)",
  };
  for (const [name, value] of Object.entries(aliases)) {
    assert.match(root, new RegExp(name.replace(/[.*+?^${}()|[\]\\]/g, "\\$&") + "\\s*:\\s*" + value.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")));
  }
  assert.match(root, /--danger\s*:/);
  assert.match(root, /--danger-border\s*:/);
  assert.match(root, /--warning-border\s*:/);
});

test("all five approved themes have dark tokens and corresponding light palettes", () => {
  const themes = ["midnight-blue", "lavender-dream", "rose-blossom", "warm-sand"];
  for (const theme of themes) {
    assert.ok(css.includes(`:root[data-theme="${theme}"]`), `missing dark palette for ${theme}`);
    assert.ok(css.includes(`:root[data-mode="light"][data-theme="${theme}"]`), `missing light palette for ${theme}`);
  }
  assert.match(css, /:root\s*\{[^}]*color-scheme:\s*dark/s);
  assert.match(css, /:root\[data-mode="light"\]\s*\{[^}]*color-scheme:\s*light/s);
});

test("system appearance follows the OS light preference for every non-default theme", () => {
  assert.match(css, /@media\s*\(prefers-color-scheme:\s*light\)/);
  assert.match(css, /:root\[data-mode="system"\]\s*\{/);
  for (const theme of ["midnight-blue", "lavender-dream", "rose-blossom", "warm-sand"]) {
    assert.ok(css.includes(`:root[data-mode="system"][data-theme="${theme}"]`), `missing system-light palette for ${theme}`);
  }
});

test("appearance controls expose all five themes and three appearance modes", () => {
  for (const theme of ["sunday-green", "midnight-blue", "lavender-dream", "rose-blossom", "warm-sand"]) {
    assert.ok(app.includes(`id: "${theme}"`), `missing theme option ${theme}`);
  }
  assert.match(app, /\["system", "light", "dark"\]/);
  assert.match(app, /aria-pressed=\{previewThemeId === theme\.id\}/);
  assert.match(app, /aria-pressed=\{appearanceMode === mode\}/);
});

test("appearance and accessibility preferences persist locally and apply to the document root", () => {
  for (const attribute of ["theme", "mode", "textSize", "density", "reduceMotion"]) {
    assert.ok(app.includes(`document.documentElement.dataset.${attribute}`), `missing root data attribute ${attribute}`);
  }
  assert.ok(app.includes('"midsunday-appearance-v1"'));
  assert.match(css, /data-text-size="large"/);
  assert.match(css, /data-text-size="largest"/);
  assert.match(css, /data-density="compact"/);
  assert.match(css, /data-reduce-motion="true"/);
});


import {
  auditCustomThemeContrast, buildCustomThemeTokens, getAccentTextColour, hasAccessibleAccentText,
  normalizeHex, parseCustomThemes, validateCustomTheme, MAX_CUSTOM_THEMES,
  exportCustomThemes, parseCustomThemeImport, mergeImportedCustomThemes,
} from "../src/appearanceThemes.ts";

test("custom theme hex values normalize safely and reject malformed input", () => {
  assert.equal(normalizeHex("#AbC"), "#aabbcc");
  assert.equal(normalizeHex("#A1B2C3"), "#a1b2c3");
  for (const value of ["red", "#12", "#12345", "#1234567", "javascript:alert(1)"]) {
    assert.equal(normalizeHex(value), null);
  }
});

test("custom theme persistence parser ignores malformed, duplicate, and excessive entries", () => {
  const valid = { id: "custom-ruby", name: "Ruby", base: "#b42335", accent: "#b42335", neutral: "#53645a" };
  const parsed = parseCustomThemes(JSON.stringify([valid, valid, null, { ...valid, id: "not-custom" }, ...Array.from({length: MAX_CUSTOM_THEMES + 3}, (_, i) => ({ ...valid, id: "custom-theme-" + i, name: "Theme " + i }))]));
  assert.equal(parsed.length, MAX_CUSTOM_THEMES);
  assert.equal(parsed[0].id, "custom-ruby");
  assert.deepEqual(parseCustomThemes("{broken"), []);
});

test("custom theme validation enforces names, colours, duplicate names, and capacity", () => {
  const saved = [{ id: "custom-ruby", name: "Ruby", base: "#b42335", accent: "#b42335", neutral: "#53645a" }];
  assert.match(validateCustomTheme("R", "#b42335", "#b42335", "#53645a", saved) ?? "", /2 and 32/);
  assert.match(validateCustomTheme("Ruby", "#b42335", "#b42335", "#53645a", saved) ?? "", /already exists/);
  assert.match(validateCustomTheme("Valid", "not-a-colour", "#b42335", "#53645a", []) ?? "", /valid colours/);
  assert.equal(validateCustomTheme("Ruby", "#b42335", "#b42335", "#53645a", saved, "custom-ruby"), null);
  const full = Array.from({length: MAX_CUSTOM_THEMES}, (_, i) => ({ ...saved[0], id: "custom-" + i, name: "Theme " + i }));
  assert.match(validateCustomTheme("Extra", "#b42335", "#b42335", "#53645a", full) ?? "", /up to/);
});

test("custom theme palettes provide complete light and dark token sets", () => {
  const theme = { id: "custom-ruby", name: "Ruby", base: "#b42335", accent: "#a3152a", neutral: "#53645a" };
  for (const mode of ["light", "dark"]) {
    const tokens = buildCustomThemeTokens(theme, mode);
    for (const token of ["--green", "--green-strong", "--app-bg", "--sidebar-bg", "--panel", "--surface", "--text-main", "--text-strong", "--muted", "--soft", "--line", "--on-accent"]) {
      assert.ok(tokens[token], `missing ${token} in ${mode} palette`);
    }
    assert.equal(tokens["--green"], theme.accent);
    for (const value of Object.values(tokens)) assert.match(value, /^#[0-9a-f]{6}$/i);
  }
});

test("custom accent text chooses the stronger black or white foreground", () => {
  assert.equal(getAccentTextColour("#111111"), "#ffffff");
  assert.equal(getAccentTextColour("#ffffff"), "#111111");
  assert.equal(hasAccessibleAccentText("#176b45"), true);
  assert.equal(hasAccessibleAccentText("#777777"), false);
});

test("all five built-in theme cards show a miniature interface preview", () => {
  const app = readFileSync(new URL("../src/App.tsx", import.meta.url), "utf8");
  const themeBlock = app.slice(app.indexOf("const APPEARANCE_THEMES"), app.indexOf("type Section"));
  assert.equal((themeBlock.match(/preview: \{/g) ?? []).length, 5);
  assert.match(app, /appearance-theme-preview-sidebar/);
  assert.match(app, /appearance-theme-preview-message/);
  assert.match(app, /appearance-theme-preview-reply/);
});

test("saved custom themes show a generated miniature palette preview", () => {
  const app = readFileSync(new URL("../src/App.tsx", import.meta.url), "utf8");
  assert.match(app, /custom-theme-saved-preview/);
  assert.match(app, /buildCustomThemeTokens\(theme, previewAppearanceMode\)/);
});


test("theme selection is staged and offers apply, cancel, and one-step revert", () => {
  assert.match(app, /const \[pendingThemeId, setPendingThemeId\] = useState<ThemeId \| null>\(null\)/);
  assert.match(app, /onClick=\{\(\) => \{ setPendingThemeId\(theme\.id\); setCustomThemeNotice\(""\); \}\}/);
  assert.match(app, /function applyPendingTheme\(\)/);
  assert.match(app, /function cancelThemePreview\(\)/);
  assert.match(app, /function revertLastTheme\(\)/);
  assert.match(app, /onClick=\{applyPendingTheme\}>Apply theme/);
  assert.match(app, /onClick=\{cancelThemePreview\}>Cancel preview/);
  assert.match(app, /onClick=\{revertLastTheme\}>Revert to previous theme/);
  assert.match(app, /theme-preview-window/);
  assert.match(app, /Save & preview theme/);
});


test("theme preview controls use valid React conditional rendering in TSX", () => {
  assert.match(app, /pendingThemeId && <>/);
  assert.match(app, /previousAppearanceTheme && !pendingThemeId && <button/);
  assert.doesNotMatch(app, /\{#if\s+pendingThemeId/);
  assert.doesNotMatch(app, /\{:else\}/);
});

test("theme preview follows the selected light or dark appearance mode", () => {
  const app = readFileSync(new URL("../src/App.tsx", import.meta.url), "utf8");
  assert.match(app, /LIGHT_APPEARANCE_PREVIEWS: Record<string, Record<string, string>>/);
  assert.match(app, /previewAppearanceMode: "light" \| "dark"/);
  assert.match(app, /appearanceMode === "system" \? \(systemPrefersLight \? "light" : "dark"\)/);
  assert.match(app, /window\.matchMedia\("\(prefers-color-scheme: light\)"\)/);
  assert.match(app, /buildCustomThemeTokens\(custom, previewAppearanceMode\)/);
  assert.match(app, /buildCustomThemeTokens\(theme, previewAppearanceMode\)/);
  for (const theme of ["sunday-green", "midnight-blue", "lavender-dream", "rose-blossom", "warm-sand"]) {
    assert.ok(app.includes(`"${theme}": { "--app-bg":`), `missing light preview palette for ${theme}`);
  }
});

test("theme preview labels the effective palette mode", () => {
  const app = readFileSync(new URL("../src/App.tsx", import.meta.url), "utf8");
  assert.match(app, /previewAppearanceMode === "light" \? "Light preview" : "Dark preview"/);
});

test("unsaved custom theme editor renders a live full-interface preview in the effective mode", () => {
  assert.match(app, /const customThemeDraft: CustomTheme =/);
  assert.match(app, /const customThemeDraftTokens = buildCustomThemeTokens\(customThemeDraft, previewAppearanceMode\)/);
  assert.match(app, /Live preview · updates as you change colours/);
  assert.match(app, /aria-label="Live custom theme interface preview"/);
  assert.match(app, /customThemeDraftTokens\["--app-bg"\]/);
  assert.match(app, /customThemeDraftTokens\["--sidebar-bg"\]/);
  assert.match(app, /customThemeDraftTokens\["--panel"\]/);
  assert.match(app, /customThemeDraftTokens\["--green"\]/);
});


test("custom theme contrast audit checks representative text and surface combinations", () => {
  const theme = { id: "custom-ruby", name: "Ruby", base: "#b42335", accent: "#176b45", neutral: "#53645a" };
  const checks = auditCustomThemeContrast(buildCustomThemeTokens(theme, "light"));
  assert.equal(checks.length, 8);
  assert.ok(checks.every((check) => Number.isFinite(check.ratio) && check.ratio >= 1));
  assert.ok(checks.every((check) => check.passes === (check.ratio >= 4.5)));
  const lowContrast = auditCustomThemeContrast({ "--text-main": "#ffffff", "--app-bg": "#ffffff", "--sidebar-bg": "#ffffff", "--panel": "#ffffff", "--surface": "#ffffff", "--text-strong": "#ffffff", "--muted": "#ffffff", "--soft": "#ffffff" });
  assert.equal(lowContrast.filter((check) => !check.passes).length, 8);
});


test("custom theme export uses a versioned portable palette-only format", () => {
  const sample = [{ id: "custom-ruby", name: "Ruby", base: "#b42335", accent: "#176b45", neutral: "#53645a" }];
  const exported = JSON.parse(exportCustomThemes(sample));
  assert.equal(exported.format, "midsunday-custom-themes");
  assert.equal(exported.version, 1);
  assert.deepEqual(exported.themes, sample);
});
test("custom theme import rejects malformed, unsupported, oversized and excessive files", () => {
  assert.ok(parseCustomThemeImport("{").error);
  assert.ok(parseCustomThemeImport(JSON.stringify({ format: "other", version: 1, themes: [] })).error);
  assert.ok(parseCustomThemeImport(" ".repeat(65537)).error);
  assert.ok(parseCustomThemeImport(JSON.stringify({ format: "midsunday-custom-themes", version: 1, themes: Array(13).fill({}) })).error);
  assert.ok(parseCustomThemeImport(JSON.stringify({ format: "midsunday-custom-themes", version: 1, themes: [{ id: "bad", name: "x" }] })).error);
});
test("custom theme import merges safely without duplicate names or exceeding the local limit", () => {
  const existing = [{ id: "custom-ruby", name: "Ruby", base: "#b42335", accent: "#176b45", neutral: "#53645a" }];
  const incoming = [
    { id: "custom-ruby", name: "Ocean", base: "#123456", accent: "#176b45", neutral: "#53645a" },
    { id: "custom-copy", name: "ruby", base: "#123456", accent: "#176b45", neutral: "#53645a" },
  ];
  const merged = mergeImportedCustomThemes(existing, incoming);
  assert.equal(merged.imported, 1); assert.equal(merged.skipped, 1); assert.equal(merged.themes.length, 2);
  assert.notEqual(merged.themes[1].id, "custom-ruby");
  const full = Array.from({ length: 12 }, (_, index) => ({ id: "custom-" + index, name: "Theme " + index, base: "#123456", accent: "#176b45", neutral: "#53645a" }));
  assert.equal(mergeImportedCustomThemes(full, incoming).themes.length, 12);
});
