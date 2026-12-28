/** Synchronously claims one UI operation slot before React state updates flush. */
export type ExclusiveOperationSlot = { current: boolean };

export function tryAcquireExclusiveOperation(slot: ExclusiveOperationSlot): boolean {
  if (slot.current) return false;
  slot.current = true;
  return true;
}

export function releaseExclusiveOperation(slot: ExclusiveOperationSlot): void {
  slot.current = false;
}
