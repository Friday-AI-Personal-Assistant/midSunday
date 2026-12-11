export type PcActionKind = "openWebsite" | "openApplication" | "openFolder";
export type PcActionPreview = {
  action: PcActionKind;
  title: string;
  target: string;
  riskTier: "t1" | "t2";
  usesNetwork: boolean;
};
export type PreparedPcAction = {
  approvalId: string;
  preview: PcActionPreview;
  expiresInSeconds: number;
};
export type RegisteredFolderScope = {
  scopeId: string;
  path: string;
  displayName: string;
};
export type DiscoveredApplication = { id: string; name: string; source: string };
export type PcControlSettings = {
  schemaVersion: number;
  enabled: boolean;
  allowedActions: PcActionKind[];
  fileDiscoveryEnabled: boolean;
  filePreviewEnabled: boolean;
};

const MAX_FOLDER_PATH_BYTES = 4096;
const MAX_DISPLAY_TEXT_BYTES = 16 * 1024;
const MAX_APPLICATIONS = 300;
const MAX_APPROVAL_LIFETIME_SECONDS = 60;
const ACTIONS = new Set<PcActionKind>(["openWebsite", "openApplication", "openFolder"]);

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

function hasExactKeys(value: Record<string, unknown>, keys: readonly string[]): boolean {
  const actual = Object.keys(value).sort();
  const expected = [...keys].sort();
  return actual.length === expected.length && actual.every((key, index) => key === expected[index]);
}

function byteLength(value: string): number {
  return new TextEncoder().encode(value).byteLength;
}

function isBoundedText(value: unknown, maxBytes: number): value is string {
  return typeof value === "string" && value.length > 0 &&
    byteLength(value) <= maxBytes && !value.includes("\0");
}

function isApprovalId(value: unknown): value is string {
  return typeof value === "string" && /^[a-f0-9]{64}$/.test(value);
}

function isApplicationId(value: unknown): value is string {
  return typeof value === "string" && /^app-[a-f0-9]{32}$/.test(value);
}

export function isValidRegisteredFolderScope(value: unknown): value is RegisteredFolderScope {
  return isRecord(value) && hasExactKeys(value, ["scopeId", "path", "displayName"]) &&
    isApprovalId(value.scopeId) &&
    isBoundedText(value.path, MAX_FOLDER_PATH_BYTES) &&
    isBoundedText(value.displayName, MAX_FOLDER_PATH_BYTES);
}

export function isValidDiscoveredApplication(value: unknown): value is DiscoveredApplication {
  return isRecord(value) && hasExactKeys(value, ["id", "name", "source"]) &&
    isApplicationId(value.id) &&
    isBoundedText(value.name, MAX_DISPLAY_TEXT_BYTES) &&
    isBoundedText(value.source, MAX_DISPLAY_TEXT_BYTES);
}

export function isValidDiscoveredApplications(value: unknown): value is DiscoveredApplication[] {
  if (!Array.isArray(value) || value.length > MAX_APPLICATIONS ||
      !value.every(isValidDiscoveredApplication)) return false;
  const ids = new Set(value.map((application) => application.id));
  return ids.size === value.length;
}

export function isValidPcControlSettings(value: unknown): value is PcControlSettings {
  if (!isRecord(value) || !hasExactKeys(value, [
    "schemaVersion", "enabled", "allowedActions", "fileDiscoveryEnabled", "filePreviewEnabled",
  ]) || value.schemaVersion !== 1 ||
      typeof value.enabled !== "boolean" ||
      typeof value.fileDiscoveryEnabled !== "boolean" ||
      typeof value.filePreviewEnabled !== "boolean" ||
      !Array.isArray(value.allowedActions) ||
      !value.allowedActions.every((action) => typeof action === "string" && ACTIONS.has(action as PcActionKind))) {
    return false;
  }
  return new Set(value.allowedActions).size === value.allowedActions.length;
}

export function isValidPcActionPreview(value: unknown, expectedAction?: PcActionKind): value is PcActionPreview {
  if (!isRecord(value) || !hasExactKeys(value, ["action", "title", "target", "riskTier", "usesNetwork"]) ||
      typeof value.action !== "string" || !ACTIONS.has(value.action as PcActionKind) ||
      (expectedAction !== undefined && value.action !== expectedAction) ||
      !isBoundedText(value.title, 128) ||
      !isBoundedText(value.target, MAX_DISPLAY_TEXT_BYTES) ||
      typeof value.usesNetwork !== "boolean") {
    return false;
  }

  const expected = value.action === "openWebsite"
    ? { title: "Open website", riskTier: "t2", usesNetwork: true }
    : value.action === "openApplication"
      ? { title: "Open application", riskTier: "t1", usesNetwork: false }
      : { title: "Open approved folder", riskTier: "t1", usesNetwork: false };

  return value.title === expected.title &&
    value.riskTier === expected.riskTier &&
    value.usesNetwork === expected.usesNetwork;
}

export function isValidPreparedPcAction(value: unknown, expectedAction: PcActionKind): value is PreparedPcAction {
  return isRecord(value) && hasExactKeys(value, ["approvalId", "preview", "expiresInSeconds"]) &&
    isApprovalId(value.approvalId) &&
    isValidPcActionPreview(value.preview, expectedAction) &&
    typeof value.expiresInSeconds === "number" &&
    Number.isSafeInteger(value.expiresInSeconds) &&
    value.expiresInSeconds >= 1 &&
    value.expiresInSeconds <= MAX_APPROVAL_LIFETIME_SECONDS;
}

export function isSamePcActionPreview(left: unknown, right: PcActionPreview): left is PcActionPreview {
  return isValidPcActionPreview(left, right.action) &&
    left.title === right.title &&
    left.target === right.target &&
    left.riskTier === right.riskTier &&
    left.usesNetwork === right.usesNetwork;
}


export function isSamePcControlSettings(value: unknown, expected: PcControlSettings): value is PcControlSettings {
  return isValidPcControlSettings(value) &&
    value.schemaVersion === expected.schemaVersion &&
    value.enabled === expected.enabled &&
    value.fileDiscoveryEnabled === expected.fileDiscoveryEnabled &&
    value.filePreviewEnabled === expected.filePreviewEnabled &&
    value.allowedActions.length === expected.allowedActions.length &&
    value.allowedActions.every((action, index) => action === expected.allowedActions[index]);
}

export function isValidPcActionApprovalAcknowledgement(value: unknown): value is null {
  return value === null;
}

export function isValidPcActionCancellationResult(value: unknown): value is boolean {
  return typeof value === "boolean";
}
