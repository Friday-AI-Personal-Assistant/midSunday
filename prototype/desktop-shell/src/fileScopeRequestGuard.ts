/** True only while an async folder operation still belongs to the active selection. */
export function isCurrentFolderScopeRequest(requestedScopeId: string, activeScopeId: string | null): boolean {
  return typeof requestedScopeId === "string" && requestedScopeId.length === 64 &&
    typeof activeScopeId === "string" && activeScopeId === requestedScopeId;
}
