export type GreetingDaypart = "first-launch" | "morning" | "afternoon" | "evening" | "night";
export type GreetingLanguage = "en" | "ur" | "roman-ur";
export type CompanionGreetingTemplate = { personalityId: string; language: GreetingLanguage; daypart: GreetingDaypart; title: string; subtitle: string };
const DAYPARTS: Record<Exclude<GreetingDaypart, "first-launch">, Record<GreetingLanguage, string>> = {
  morning: { en: "Good morning", ur: "صبح بخیر", "roman-ur": "Subah bakhair" },
  afternoon: { en: "Good afternoon", ur: "دوپہر بخیر", "roman-ur": "Dopehar bakhair" },
  evening: { en: "Good evening", ur: "شام بخیر", "roman-ur": "Shaam bakhair" },
  night: { en: "Good evening", ur: "شب بخیر", "roman-ur": "Shab bakhair" }
};
function getDaypart(hour: number): Exclude<GreetingDaypart, "first-launch"> {
  if (!Number.isInteger(hour) || hour < 0 || hour > 23) return "morning";
  if (hour >= 8 && hour < 12) return "morning";
  if (hour >= 12 && hour < 17) return "afternoon";
  if (hour >= 17 && hour < 21) return "evening";
  return "night";
}
function cleanDisplayName(value: string, fallback: string) {
  const cleaned = Array.from(String(value ?? "").trim().replace(/[\u0000-\u001f\u007f]/g, " ")).slice(0, 48).join("").trim();
  return cleaned || fallback;
}
function defaultSubtitle(personality: string, nickname: string, language: GreetingLanguage) {
  const affectionate = personality === "girlfriend" || personality === "boyfriend";
  const mentor = personality === "mentor";
  const professional = personality === "professional";
  const custom = personality === "custom" || String(personality).startsWith("profile:");
  if (language === "ur") return affectionate ? "میں " + nickname + " ہوں، بتائیں آج آپ کے دل میں کیا ہے؟"
    : mentor ? "میں " + nickname + " ہوں۔ آج کیا سیکھنا یا سمجھنا چاہیں گے؟"
    : professional ? "میں " + nickname + " ہوں۔ آج میں آپ کی کس کام میں مدد کر سکتا ہوں؟"
    : "میں " + nickname + " ہوں۔ آج آپ کس بارے میں بات کرنا چاہیں گے؟";
  if (language === "roman-ur") return affectionate ? "Main " + nickname + " hoon jaan, batao aaj kya chal raha hai?"
    : mentor ? "Main " + nickname + " hoon. Aaj kya seekhna ya samajhna chahoge?"
    : professional ? "Main " + nickname + " hoon. Aaj main aap ki kis kaam mein madad kar sakta hoon?"
    : "Main " + nickname + " hoon. Aaj aap kis baare mein baat karna chahenge?";
  return affectionate ? "I'm " + nickname + ", love. What's on your mind?"
    : mentor ? "I'm " + nickname + ". What would you like to learn or work through?"
    : professional ? "I'm " + nickname + ". How can I help you today?"
    : custom ? "I'm " + nickname + ". What would you like to explore today?"
    : "I'm " + nickname + ". What's on your mind?";
}
function defaultFirstLaunchSubtitle(personality: string, nickname: string, language: GreetingLanguage) {
  const affectionate = personality === "girlfriend" || personality === "boyfriend";
  const mentor = personality === "mentor";
  const professional = personality === "professional";
  const custom = personality === "custom" || String(personality).startsWith("profile:");
  if (language === "ur") return affectionate ? "میں " + nickname + " ہوں جان۔ آپ سے مل کر خوشی ہوئی۔ آج کیا بات کرنا چاہیں گے؟"
    : mentor ? "میں " + nickname + " ہوں۔ آپ سے مل کر خوشی ہوئی۔ آج کیا سیکھنا چاہیں گے؟"
    : professional ? "میں " + nickname + " ہوں۔ خوش آمدید۔ آج میں آپ کی کس کام میں مدد کر سکتا ہوں؟"
    : custom ? "میں " + nickname + " ہوں۔ خوش آمدید۔ آپ کس بارے میں بات کرنا چاہیں گے؟"
    : "میں " + nickname + " ہوں۔ آپ سے مل کر خوشی ہوئی۔ آج کس بات سے شروع کریں؟";
  if (language === "roman-ur") return affectionate ? "Main " + nickname + " hoon jaan. Aap se mil kar bohat khushi hui. Aaj kya baat karein?"
    : mentor ? "Main " + nickname + " hoon. Aap se mil kar khushi hui. Aaj kya seekhna chahenge?"
    : professional ? "Main " + nickname + " hoon. Khush aamdeed. Aaj main aap ki kis kaam mein madad kar sakta hoon?"
    : custom ? "Main " + nickname + " hoon. Khush aamdeed. Aap kis baare mein baat karna chahenge?"
    : "Main " + nickname + " hoon. Aap se mil kar khushi hui. Aaj kis baat se shuru karein?";
  return affectionate ? "I'm " + nickname + ", love. It's lovely to meet you. What's on your mind?"
    : mentor ? "I'm " + nickname + ". It's good to meet you. What would you like to learn?"
    : professional ? "I'm " + nickname + ". Welcome. How can I help you today?"
    : custom ? "I'm " + nickname + ". It's good to have you here. What would you like to explore?"
    : "I'm " + nickname + ". It's good to have you here.";
}
export function getDefaultGreetingTemplate(personalityId: string, language: GreetingLanguage, daypart: GreetingDaypart, nickname = "Sunday"): CompanionGreetingTemplate {
  const safeNickname = cleanDisplayName(nickname, "Sunday");
  const title = daypart === "first-launch"
    ? (language === "ur" ? "خوش آمدید، {name}!" : language === "roman-ur" ? "Khush aamdeed, {name}!" : "Welcome, {name}!")
    : (language === "ur" ? DAYPARTS[daypart][language] + "، {name}!" : DAYPARTS[daypart][language] + ", {name}!");
  return { personalityId, language, daypart, title,
    subtitle: daypart === "first-launch"
      ? defaultFirstLaunchSubtitle(personalityId, safeNickname, language)
      : defaultSubtitle(personalityId, safeNickname, language) };
}
export function getGreetingTemplate(templates: CompanionGreetingTemplate[], personalityId: string, language: GreetingLanguage, daypart: GreetingDaypart, nickname = "Sunday"): CompanionGreetingTemplate {
  return templates.find((item) => item.personalityId === personalityId && item.language === language && item.daypart === daypart)
    ?? getDefaultGreetingTemplate(personalityId, language, daypart, nickname);
}
export function renderGreetingTemplate(template: CompanionGreetingTemplate, nickname: string, preferredName = "", includePreferredName = false): { title: string; subtitle: string } {
  const safeNickname = cleanDisplayName(nickname, "Sunday");
  const safeName = includePreferredName ? cleanDisplayName(preferredName, "") : "";
  const render = (value: string) => value.replace(/\{companion\}/g, safeNickname).replace(/\{name\}/g, safeName);
  return {
    title: render(template.title).replace(/[,،]\s*!/g, "!").replace(/\s{2,}/g, " ").trim(),
    subtitle: render(template.subtitle).replace(/\s{2,}/g, " ").trim()
  };
}
export function buildLocalGreeting(companionNickname: string = "Sunday", personality: string = "best-friend", preferredName: string = "", includePreferredName: boolean = false, now: Date = new Date(), locale: string = "en", templates: CompanionGreetingTemplate[] = [], firstLaunch = false, replyLanguagePreference = "auto") {
  const nickname = cleanDisplayName(companionNickname, "Sunday");
  const language: GreetingLanguage = replyLanguagePreference === "english" ? "en"
    : replyLanguagePreference === "urdu" ? "ur"
    : replyLanguagePreference === "roman-urdu" ? "roman-ur"
    : String(locale).toLowerCase().startsWith("ur") ? "ur" : "en";
  const daypart: GreetingDaypart = firstLaunch ? "first-launch" : getDaypart(now instanceof Date ? now.getHours() : NaN);
  const override = templates.find((item) => item.personalityId === personality && item.language === language && item.daypart === daypart);
  if (override) return { ...renderGreetingTemplate(override, nickname, preferredName, includePreferredName), daypart, language };
  if (daypart === "first-launch") {
    const firstLaunchTemplate = getDefaultGreetingTemplate(personality, language, daypart, nickname);
    return { ...renderGreetingTemplate(firstLaunchTemplate, nickname, preferredName, includePreferredName), daypart, language };
  }
  const greeting = DAYPARTS[daypart][language];
  const userName = includePreferredName ? cleanDisplayName(preferredName, "") : "";
  const addressed = userName ? greeting + (language === "ur" ? "، " : ", ") + userName : greeting;
  const subtitle = defaultSubtitle(personality, nickname, language);
  const affectionate = personality === "girlfriend" || personality === "boyfriend";
  return { title: addressed + (affectionate && language === "en" && !userName ? ", love!" : "!"), subtitle, daypart, language };
}
