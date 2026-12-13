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
  const girlfriend = buildLocalGreeting("Sunday","girlfriend","",false,at(9));
  assert.match(girlfriend.title,/love/);
  assert.match(girlfriend.subtitle,/love/);
  const bestFriend = buildLocalGreeting("Sunday","best-friend","",false,at(9));
  assert.equal(bestFriend.title,"Good morning!");
  assert.match(buildLocalGreeting("Sunday","mentor","",false,at(9)).subtitle,/learn/);
  assert.match(buildLocalGreeting("Sunday","professional","",false,at(9)).subtitle,/How can I help/);
  assert.match(buildLocalGreeting("Sunday","profile:study","",false,at(9)).subtitle,/explore/);
});
test("bounds display names and removes control characters", () => {
  const g=buildLocalGreeting("Nova\nInjected","best-friend","Ahmad\nInjected",true,at(9));
  assert.equal(g.subtitle.includes("\n"),false); assert.match(g.title,/Ahmad Injected/); assert.match(g.subtitle,/Nova Injected/);
  assert.equal(buildLocalGreeting("x".repeat(80),"best-friend","",false,at(9)).subtitle.match(/x/g).length,48);
});

test("returns independent default templates for companion, language, and occasion", async () => {
  const { getGreetingTemplate } = await import("../src/companionGreeting.ts");
  const en = getGreetingTemplate([], "mentor", "en", "morning", "Nova");
  const ur = getGreetingTemplate([], "mentor", "ur", "morning", "Nova");
  const night = getGreetingTemplate([], "mentor", "en", "night", "Nova");
  assert.match(en.title, /Good morning/);
  assert.match(ur.title, /صبح بخیر/);
  assert.match(night.title, /Good evening/);
  assert.match(en.subtitle, /learn/);
});
test("renders only the enabled preferred name and safely substitutes companion nickname", async () => {
  const { renderGreetingTemplate } = await import("../src/companionGreeting.ts");
  const template = { personalityId: "best-friend", language: "en", daypart: "morning", title: "Hello, {name}!", subtitle: "I'm {companion}. Welcome back." };
  assert.deepEqual(renderGreetingTemplate(template, "Nova", "Ahmad", false), { title: "Hello!", subtitle: "I'm Nova. Welcome back." });
  assert.deepEqual(renderGreetingTemplate(template, "Nova", "Ahmad", true), { title: "Hello, Ahmad!", subtitle: "I'm Nova. Welcome back." });
});
test("applies only the exact companion, language, and daypart override", () => {
  const templates = [{ personalityId: "mentor", language: "en", daypart: "morning", title: "Ready to learn, {name}!", subtitle: "Let's begin with {companion}." }];
  const custom = buildLocalGreeting("Nova", "mentor", "Ahmad", true, at(9), "en", templates);
  const otherLanguage = buildLocalGreeting("Nova", "mentor", "Ahmad", true, at(9), "ur", templates);
  assert.equal(custom.title, "Ready to learn, Ahmad!");
  assert.equal(custom.subtitle, "Let's begin with Nova.");
  assert.equal(otherLanguage.language, "ur");
  assert.match(otherLanguage.title, /صبح بخیر/);
});

test("uses the first-launch template only for a genuinely new local profile", () => {
  const templates = [{ personalityId: "best-friend", language: "en", daypart: "first-launch", title: "Welcome, {name}!", subtitle: "I'm {companion}. Glad you're here." }];
  const first = buildLocalGreeting("Nova", "best-friend", "Ahmad", true, at(9), "en", templates, true);
  const returning = buildLocalGreeting("Nova", "best-friend", "Ahmad", true, at(9), "en", templates, false);
  assert.equal(first.daypart, "first-launch");
  assert.equal(first.title, "Welcome, Ahmad!");
  assert.equal(first.subtitle, "I'm Nova. Glad you're here.");
  assert.equal(returning.daypart, "morning");
  assert.equal(returning.title, "Good morning, Ahmad!");
});
test("first-launch greeting omits an unapproved preferred name", () => {
  const first = buildLocalGreeting("Sunday", "best-friend", "Ahmad", false, at(9), "ur-PK", [], true);
  assert.equal(first.daypart, "first-launch");
  assert.equal(first.title, "خوش آمدید!");
});

test("uses safe built-in English and Urdu first-launch defaults without saved overrides", () => {
  const english = buildLocalGreeting("Sunday", "best-friend", "", false, at(9), "en", [], true);
  const urdu = buildLocalGreeting("Sunday", "best-friend", "", false, at(9), "ur-PK", [], true);
  assert.equal(english.daypart, "first-launch");
  assert.equal(english.title, "Welcome!");
  assert.match(english.subtitle, /I'm Sunday/);
  assert.equal(urdu.daypart, "first-launch");
  assert.equal(urdu.title, "خوش آمدید!");
  assert.match(urdu.subtitle, /Sunday/);
});

test("supports explicit Roman Urdu greetings regardless of system locale", () => {
  const g = buildLocalGreeting("Sunday", "girlfriend", "Ahmad", true, at(9), "ur-PK", [], false, "roman-urdu");
  assert.equal(g.language, "roman-ur");
  assert.equal(g.title, "Subah bakhair, Ahmad!");
  assert.match(g.subtitle, /^Main Sunday hoon jaan/);
});

test("supports Roman Urdu first-launch defaults and explicit language overrides", () => {
  const first = buildLocalGreeting("Nova", "best-friend", "", false, at(9), "en", [], true, "roman-urdu");
  assert.equal(first.title, "Khush aamdeed!");
  assert.match(first.subtitle, /^Main Nova hoon/);
  assert.equal(buildLocalGreeting("Sunday", "best-friend", "", false, at(9), "ur-PK", [], false, "english").language, "en");
  assert.equal(buildLocalGreeting("Sunday", "best-friend", "", false, at(9), "en", [], false, "urdu").language, "ur");
});

test("supports custom Roman Urdu greeting templates independently", async () => {
  const { getGreetingTemplate } = await import("../src/companionGreeting.ts");
  const template = getGreetingTemplate([], "mentor", "roman-ur", "morning", "Nova");
  assert.equal(template.title, "Subah bakhair, {name}!");
  assert.match(template.subtitle, /^Main Nova hoon/);
  const custom = buildLocalGreeting("Nova", "mentor", "Ahmad", true, at(9), "en", [
    { personalityId: "mentor", language: "roman-ur", daypart: "morning", title: "Tayyar ho, {name}?", subtitle: "Chalo {companion} ke saath seekhte hain." }
  ], false, "roman-urdu");
  assert.equal(custom.title, "Tayyar ho, Ahmad?");
  assert.equal(custom.subtitle, "Chalo Nova ke saath seekhte hain.");
});

test("first-launch defaults reflect the selected personality in all supported languages", async () => {
  const { getDefaultGreetingTemplate } = await import("../src/companionGreeting.ts");
  const cases = [
    ["girlfriend", "love", "جان", "jaan"],
    ["boyfriend", "love", "جان", "jaan"],
    ["mentor", "learn", "سیکھنا", "seekhna"],
    ["professional", "How can I help", "مدد", "madad"],
    ["best-friend", "good to have you here", "مل کر خوشی", "mil kar khushi"]
  ];
  for (const [personality, english, urdu, romanUrdu] of cases) {
    assert.ok(getDefaultGreetingTemplate(personality, "en", "first-launch", "Nova").subtitle.includes(english), personality + " English");
    assert.ok(getDefaultGreetingTemplate(personality, "ur", "first-launch", "Nova").subtitle.includes(urdu), personality + " Urdu");
    assert.ok(getDefaultGreetingTemplate(personality, "roman-ur", "first-launch", "Nova").subtitle.toLowerCase().includes(romanUrdu.toLowerCase()), personality + " Roman Urdu");
  }
});
