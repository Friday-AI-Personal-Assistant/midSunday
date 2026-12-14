export type ConversationCompanionMap = Record<string, string>;

export function reassignDeletedConversationCompanion(
  companions: ConversationCompanionMap,
  deletedPersonalityId: string,
  fallbackPersonalityId = "best-friend"
): ConversationCompanionMap {
  return Object.fromEntries(
    Object.entries(companions).map(([conversationId, personalityId]) => [
      conversationId,
      personalityId === deletedPersonalityId ? fallbackPersonalityId : personalityId
    ])
  );
}

export function setConversationCompanion(
  companions: ConversationCompanionMap,
  conversationId: number,
  personalityId: string
): ConversationCompanionMap {
  return { ...companions, [String(conversationId)]: personalityId };
}

export function removeConversationCompanion(
  companions: ConversationCompanionMap,
  conversationId: number
): ConversationCompanionMap {
  const next = { ...companions };
  delete next[String(conversationId)];
  return next;
}


const BUILT_IN_PERSONALITIES = new Set(["best-friend", "girlfriend", "boyfriend", "mentor", "professional", "custom"]);

/** Resolve persisted chat selections against the personalities that still exist. */
export function resolveConversationCompanion(
  personalityId: unknown,
  availableProfileIds: readonly string[],
  fallbackPersonalityId = "best-friend"
): string {
  const fallbackIsAvailable = BUILT_IN_PERSONALITIES.has(fallbackPersonalityId)
    || (fallbackPersonalityId.startsWith("profile:") && availableProfileIds.includes(fallbackPersonalityId.slice("profile:".length)));
  const fallback = fallbackIsAvailable ? fallbackPersonalityId : "best-friend";
  if (typeof personalityId !== "string") return fallback;
  if (BUILT_IN_PERSONALITIES.has(personalityId)) return personalityId;
  if (personalityId.startsWith("profile:") && availableProfileIds.includes(personalityId.slice("profile:".length))) {
    return personalityId;
  }
  return fallback;
}


/** Publish a new in-memory map only after its durable local write succeeds. */
export function persistConversationCompanionMap(
  next: ConversationCompanionMap,
  persist: (value: ConversationCompanionMap) => boolean
): ConversationCompanionMap | null {
  return persist(next) ? next : null;
}


/** Remove mappings for deleted conversations and repair selections against current profiles. */
export function reconcileConversationCompanionMap(
  companions: ConversationCompanionMap,
  conversationIds: readonly number[],
  availableProfileIds: readonly string[],
  fallbackPersonalityId = "best-friend"
): ConversationCompanionMap {
  const existingIds = new Set(conversationIds.filter((id) => Number.isSafeInteger(id) && id > 0).map(String));
  const reconciled: ConversationCompanionMap = {};
  for (const [conversationId, personalityId] of Object.entries(companions)) {
    if (!existingIds.has(conversationId)) continue;
    reconciled[conversationId] = resolveConversationCompanion(personalityId, availableProfileIds, fallbackPersonalityId);
  }
  return reconciled;
}
