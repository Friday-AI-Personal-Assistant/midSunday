import test from "node:test";
import assert from "node:assert/strict";
import { detectRegionProfile, normalizeRegionPreference, resolveRegionProfile, resolveReplyLanguagePreference } from "../src/regionLanguage.ts";
test("detects Pakistan from locale region regardless of language", () => {
  assert.equal(detectRegionProfile("ur-PK", "Europe/London"), "pakistan");
  assert.equal(detectRegionProfile("en-PK", "America/New_York"), "pakistan");
  assert.equal(detectRegionProfile("en-Latn-PK", "UTC"), "pakistan");
});
test("uses Asia/Karachi as a supporting local region hint", () => {
  assert.equal(detectRegionProfile("en-US", "Asia/Karachi"), "pakistan");
  assert.equal(detectRegionProfile("en-US", "America/Chicago"), "international");
});
test("manual region selection overrides automatic locale and time-zone hints", () => {
  assert.equal(resolveRegionProfile("pakistan", "en-US", "America/New_York"), "pakistan");
  assert.equal(resolveRegionProfile("international", "ur-PK", "Asia/Karachi"), "international");
  assert.equal(resolveRegionProfile("auto", "ur-PK", "UTC"), "pakistan");
});
test("region default selects Roman Urdu in Pakistan and message matching elsewhere", () => {
  assert.equal(resolveReplyLanguagePreference("region-default", "auto", "en-PK", "UTC"), "roman-urdu");
  assert.equal(resolveReplyLanguagePreference("region-default", "pakistan", "en-US", "UTC"), "roman-urdu");
  assert.equal(resolveReplyLanguagePreference("region-default", "international", "ur-PK", "Asia/Karachi"), "auto");
});
test("explicit saved language choices override the regional default", () => {
  for (const language of ["auto", "english", "urdu", "roman-urdu"]) {
    assert.equal(resolveReplyLanguagePreference(language, "pakistan", "ur-PK", "Asia/Karachi"), language);
  }
});
test("unknown region values safely normalize to automatic detection", () => {
  assert.equal(normalizeRegionPreference("unknown"), "auto");
  assert.equal(resolveRegionProfile("unknown", "ur-PK", "UTC"), "pakistan");
});
