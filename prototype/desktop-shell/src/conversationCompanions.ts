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
