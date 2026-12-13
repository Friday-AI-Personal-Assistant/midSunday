const DAYPARTS = {
  morning: { en: "Good morning", ur: "صبح بخیر" },
  afternoon: { en: "Good afternoon", ur: "دوپہر بخیر" },
  evening: { en: "Good evening", ur: "شام بخیر" },
  night: { en: "Good evening", ur: "شب بخیر" }
};
function getDaypart(hour: number) {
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
export function buildLocalGreeting(companionNickname: string = "Sunday", personality: string = "best-friend", preferredName: string = "", includePreferredName: boolean = false, now: Date = new Date(), locale: string = "en") {
  const nickname = cleanDisplayName(companionNickname, "Sunday");
  const userName = includePreferredName ? cleanDisplayName(preferredName, "") : "";
  const language = String(locale).toLowerCase().startsWith("ur") ? "ur" : "en";
  const daypart = getDaypart(now instanceof Date ? now.getHours() : NaN);
  const greeting = DAYPARTS[daypart][language];
  const addressed = userName ? greeting + (language === "ur" ? "، " : ", ") + userName : greeting;
  const affectionate = personality === "girlfriend" || personality === "boyfriend";
  const mentor = personality === "mentor";
  const professional = personality === "professional";
  const custom = personality === "custom" || String(personality).startsWith("profile:");
  let subtitle;
  if (language === "ur") {
    subtitle = affectionate ? "میں " + nickname + " ہوں، بتائیں آج آپ کے دل میں کیا ہے؟"
      : mentor ? "میں " + nickname + " ہوں۔ آج کیا سیکھنا یا سمجھنا چاہیں گے؟"
      : professional ? "میں " + nickname + " ہوں۔ آج میں آپ کی کس کام میں مدد کر سکتا ہوں؟"
      : "میں " + nickname + " ہوں۔ آج آپ کس بارے میں بات کرنا چاہیں گے؟";
  } else {
    subtitle = affectionate ? "I'm " + nickname + ", love. What's on your mind?"
      : mentor ? "I'm " + nickname + ". What would you like to learn or work through?"
      : professional ? "I'm " + nickname + ". How can I help you today?"
      : custom ? "I'm " + nickname + ". What would you like to explore today?"
      : "I'm " + nickname + ". What's on your mind?";
  }
  return { title: addressed + (affectionate && language === "en" && !userName ? ", love!" : "!"), subtitle, daypart, language };
}
