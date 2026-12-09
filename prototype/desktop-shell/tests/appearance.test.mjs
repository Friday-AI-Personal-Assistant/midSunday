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
  assert.match(app, /aria-pressed=\{appearanceTheme === theme\.id\}/);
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
