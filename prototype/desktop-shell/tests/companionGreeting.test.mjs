import test from "node:test";
import assert from "node:assert/strict";
import { buildLocalGreeting } from "../src/companionGreeting.ts";
const at = (hour) => new Date(2026, 5, 15, hour, 0, 0);
test("selects dayparts from the local device hour", () => {
  assert.equal(buildLocalGreeting("Sunday","best-friend","",false,at(8)).daypart,"morning");
  assert.equal(buildLocalGreeting("Sunday","best-friend","",false,at(12)).daypart,"afternoon");
  assert.equal(buildLocalGreeting("Sunday","best-friend","",false,at(17)).daypart,"evening");
  assert.equal(buildLocalGreeting("Sunday","best-friend","",false,at(22)).daypart,"night");
});
test("uses the configured companion nickname", () => {
  const g=buildLocalGreeting("Nova","best-friend","",false,at(9));
  assert.match(g.subtitle,/I'm Nova/); assert.match(g.title,/Good morning/);
});
test("includes preferred name only when enabled", () => {
  assert.equal(buildLocalGreeting("Sunday","best-friend","Ahmad",false,at(9)).title,"Good morning!");
  assert.equal(buildLocalGreeting("Sunday","best-friend","Ahmad",true,at(9)).title,"Good morning, Ahmad!");
});
test("uses Urdu copy for an Urdu system locale", () => {
  const g=buildLocalGreeting("Sunday","best-friend","",false,at(9),"ur-PK");
  assert.equal(g.language,"ur"); assert.equal(g.title,"صبح بخیر!");
});
test("adapts copy to companion personality", () => {
  assert.match(buildLocalGreeting("Sunday","girlfriend","",false,at(9)).subtitle,/love/);
  assert.match(buildLocalGreeting("Sunday","mentor","",false,at(9)).subtitle,/learn/);
  assert.match(buildLocalGreeting("Sunday","professional","",false,at(9)).subtitle,/How can I help/);
  assert.match(buildLocalGreeting("Sunday","profile:study","",false,at(9)).subtitle,/explore/);
});
test("bounds display names and removes control characters", () => {
  const g=buildLocalGreeting("Nova\nInjected","best-friend","Ahmad\nInjected",true,at(9));
  assert.equal(g.subtitle.includes("\n"),false); assert.match(g.title,/Ahmad Injected/); assert.match(g.subtitle,/Nova Injected/);
  assert.equal(buildLocalGreeting("x".repeat(80),"best-friend","",false,at(9)).subtitle.match(/x/g).length,48);
});
