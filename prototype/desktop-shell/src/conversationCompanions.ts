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
