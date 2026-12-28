/** True only while an async operation still owns the latest request slot. */
export function isCurrentAsyncRequest(requestedId: number, activeId: number, isMounted = true): boolean {
  return isMounted && Number.isSafeInteger(requestedId) && requestedId > 0 &&
    Number.isSafeInteger(activeId) && activeId > 0 &&
    requestedId === activeId;
}
