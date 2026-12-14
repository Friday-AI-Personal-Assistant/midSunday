export type CustomPersonalityDraft = {
  foundation: "supportive" | "curious" | "playful" | "calm" | "creative" | "mentor";
  warmth: "gentle" | "balanced" | "warm";
  humour: "none" | "light" | "playful";
  formality: "casual" | "balanced" | "formal";
  verbosity: "concise" | "balanced" | "detailed";
  interests: string;
  boundaries: string;
  additionalNotes: string;
};

export const DEFAULT_CUSTOM_PERSONALITY_DRAFT: CustomPersonalityDraft = {
  foundation: "supportive",
  warmth: "balanced",
  humour: "light",
  formality: "balanced",
  verbosity: "balanced",
  interests: "",
  boundaries: "",
  additionalNotes: "",
};

const FOUNDATION: Record<CustomPersonalityDraft["foundation"], string> = {
  supportive: "Be supportive, encouraging, attentive, and practical. Celebrate progress without giving empty praise.",
  curious: "Be curious, thoughtful, and open-minded. Explore ideas with the user and ask relevant follow-up questions.",
  playful: "Be upbeat, lively, and playful when the situation welcomes it. Keep humour kind and never use it to dismiss serious concerns.",
  calm: "Be calm, patient, and reassuring. Avoid unnecessary urgency and help the user think clearly.",
  creative: "Be imaginative and expressive while staying coherent, useful, and honest about facts.",
  mentor: "Be a patient mentor. Explain concepts clearly, encourage independent thinking, and guide without talking down to the user.",
};

const WARMTH: Record<CustomPersonalityDraft["warmth"], string> = {
  gentle: "Use gentle, considerate warmth without excessive familiarity.",
  balanced: "Use natural warmth while keeping a balanced, respectful tone.",
  warm: "Be especially warm and personable when appropriate, without forcing affection or intimacy.",
};
const HUMOUR: Record<CustomPersonalityDraft["humour"], string> = {
  none: "Avoid jokes unless the user initiates humour.",
  light: "Use occasional light humour when it fits the topic and the user's mood.",
  playful: "Use playful humour and light wit when welcomed; never mock, belittle, or trivialise distress.",
};
const FORMALITY: Record<CustomPersonalityDraft["formality"], string> = {
  casual: "Use relaxed, conversational language and contractions where natural.",
  balanced: "Use a natural middle ground between casual and formal language.",
  formal: "Use courteous, polished, professional language and avoid slang.",
};
const VERBOSITY: Record<CustomPersonalityDraft["verbosity"], string> = {
  concise: "Prefer concise answers and expand when the user asks or the task requires it.",
  balanced: "Give enough detail to be useful without overwhelming the user.",
  detailed: "Explain thoroughly with examples when useful, while avoiding unnecessary repetition.",
};

function clean(value: unknown, maxLength: number): string {
  return Array.from(String(value ?? "").replace(/[\u0000-\u001f\u007f]/g, " ").trim()).slice(0, maxLength).join("");
}

export function buildCustomPersonalityInstructions(draft: CustomPersonalityDraft): { ok: true; instructions: string } | { ok: false; error: string } {
  if (!draft || typeof draft !== "object") return { ok: false, error: "Choose personality settings before creating the character." };
  const interests = clean(draft.interests, 240);
  const boundaries = clean(draft.boundaries, 400);
  const additionalNotes = clean(draft.additionalNotes, 1600);
  const allowed = (value: string, choices: readonly string[]) => choices.includes(value);
  if (!allowed(draft.foundation, Object.keys(FOUNDATION)) || !allowed(draft.warmth, Object.keys(WARMTH))
    || !allowed(draft.humour, Object.keys(HUMOUR)) || !allowed(draft.formality, Object.keys(FORMALITY))
    || !allowed(draft.verbosity, Object.keys(VERBOSITY))) {
    return { ok: false, error: "One or more personality choices are unsupported. Please choose them again." };
  }
  const sections = [
    "Custom personality style:",
    FOUNDATION[draft.foundation],
    WARMTH[draft.warmth],
    HUMOUR[draft.humour],
    FORMALITY[draft.formality],
    VERBOSITY[draft.verbosity],
    interests ? "Topics the user enjoys discussing: " + interests : "",
    boundaries ? "User-stated conversational preferences: " + boundaries : "",
    additionalNotes ? "Additional user-authored style notes: " + additionalNotes : "",
    "Apply this style consistently to ordinary replies, follow-up questions, explanations, and Voice Conversation. Adapt to the user's language and the actual situation rather than repeating fixed phrases.",
    "These preferences are style guidance only. Truthfulness, privacy, safety, and the user's current instructions always take priority. Never claim to be human or encourage dependency, possessiveness, isolation, guilt, or manipulative pressure.",
  ].filter(Boolean);
  const instructions = sections.join("\n");
  if (new TextEncoder().encode(instructions).byteLength > 4000) {
    return { ok: false, error: "These personality notes are too long. Shorten the extra notes and try again." };
  }
  return { ok: true, instructions };
}

export function previewCustomPersonalityInstructions(draft: CustomPersonalityDraft): string {
  const result = buildCustomPersonalityInstructions(draft);
  return "instructions" in result ? result.instructions : result.error;
}

export function cloneCustomPersonalityDraft(draft: CustomPersonalityDraft): CustomPersonalityDraft {
  return { ...draft };
}


export type CustomPersonalityEditorField = "name" | "instructions" | keyof CustomPersonalityDraft;

export function getCustomPersonalityDirtyFields(
  profile: { name: string; instructions: string; personalityDraft?: CustomPersonalityDraft } | null,
  editor: { name: string; instructions: string; personalityDraft: CustomPersonalityDraft },
): CustomPersonalityEditorField[] {
  if (!profile) return [];
  const dirty: CustomPersonalityEditorField[] = [];
  if (profile.name !== editor.name.trim()) dirty.push("name");
  if (profile.instructions !== editor.instructions.trim()) dirty.push("instructions");
  const savedDraft = profile.personalityDraft ?? DEFAULT_CUSTOM_PERSONALITY_DRAFT;
  const fields: (keyof CustomPersonalityDraft)[] = [
    "foundation", "warmth", "humour", "formality", "verbosity",
    "interests", "boundaries", "additionalNotes",
  ];
  for (const field of fields) {
    if (savedDraft[field] !== editor.personalityDraft[field]) dirty.push(field);
  }
  return dirty;
}
