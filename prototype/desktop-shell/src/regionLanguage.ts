export type RegionPreference = "auto" | "pakistan" | "international";
export type ReplyLanguagePreference = "region-default" | "auto" | "english" | "urdu" | "roman-urdu";
const REGION_PREFERENCE_VALUES: readonly RegionPreference[] = ["auto", "pakistan", "international"];
export function normalizeRegionPreference(value: unknown): RegionPreference {
  return REGION_PREFERENCE_VALUES.includes(value as RegionPreference) ? value as RegionPreference : "auto";
}
export function detectRegionProfile(locale: string, timeZone: string): Exclude<RegionPreference, "auto"> {
  const localeParts = String(locale ?? "").trim().replace(/_/g, "-").split("-");
  if (localeParts.some((part) => part.toUpperCase() === "PK")) return "pakistan";
  if (String(timeZone ?? "").trim().toLowerCase() === "asia/karachi") return "pakistan";
  return "international";
}
export function resolveRegionProfile(preference: RegionPreference, locale: string, timeZone: string): Exclude<RegionPreference, "auto"> {
  const normalized = normalizeRegionPreference(preference);
  return normalized === "auto" ? detectRegionProfile(locale, timeZone) : normalized;
}
export function resolveReplyLanguagePreference(replyPreference: ReplyLanguagePreference, regionPreference: RegionPreference, locale: string, timeZone: string): Exclude<ReplyLanguagePreference, "region-default"> {
  if (replyPreference !== "region-default") return replyPreference;
  return resolveRegionProfile(regionPreference, locale, timeZone) === "pakistan" ? "roman-urdu" : "auto";
}
