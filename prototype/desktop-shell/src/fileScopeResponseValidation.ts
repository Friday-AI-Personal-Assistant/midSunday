export type PcFileEntry = {
  relativePath: string;
  name: string;
  kind: "file" | "folder";
  sizeBytes: number | null;
};

export type PcFileSearchResult = {
  entries: PcFileEntry[];
  truncated: boolean;
  scannedEntries: number;
};

export type PcFilePreviewResult = {
  content: string;
  bytesRead: number;
  truncated: boolean;
  sessionBytesUsed: number;
  sessionBytesLimit: number;
  previewRequestsUsed: number;
  previewRequestsLimit: number;
};

const MAX_SEARCH_RESULTS = 500;
const MAX_REPORTED_SCANNED_ENTRIES = 500;
const MAX_RELATIVE_PATH_BYTES = 2048;
const MAX_RELATIVE_PATH_COMPONENTS = 5;
const MAX_PREVIEW_BYTES = 64 * 1024;
const MAX_SESSION_PREVIEW_BYTES = 256 * 1024;
const MAX_PREVIEW_REQUESTS = 128;

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

function utf8ByteLength(value: string): number {
  return new TextEncoder().encode(value).byteLength;
}

/** Mirrors the native capability-relative path grammar and depth boundary. */
export function isValidPcRelativePath(value: unknown): value is string {
  if (typeof value !== "string" || value.length === 0 ||
      utf8ByteLength(value) > MAX_RELATIVE_PATH_BYTES ||
      value.includes("\\") || value.includes("\0") || value.includes(":") ||
      value.startsWith("/")) {
    return false;
  }

  const components = value.split("/");
  return components.length <= MAX_RELATIVE_PATH_COMPONENTS &&
    components.every((component) => component.length > 0 && component !== "." && component !== "..");
}

function isValidSearchEntry(value: unknown): value is PcFileEntry {
  if (!isRecord(value) || typeof value.name !== "string" || value.name.length === 0 ||
      utf8ByteLength(value.name) > MAX_RELATIVE_PATH_BYTES ||
      value.name.includes("/") || value.name.includes("\\") || value.name.includes("\0") ||
      !isValidPcRelativePath(value.relativePath) ||
      value.relativePath.split("/")[value.relativePath.split("/").length - 1] !== value.name ||
      (value.kind !== "file" && value.kind !== "folder")) {
    return false;
  }

  if (value.kind === "file") {
    return typeof value.sizeBytes === "number" &&
      Number.isSafeInteger(value.sizeBytes) && value.sizeBytes >= 0;
  }
  return value.sizeBytes === null;
}

/** Reject malformed or out-of-contract IPC search payloads before rendering them. */
export function isValidPcFileSearchResult(value: unknown): value is PcFileSearchResult {
  if (!isRecord(value) || !Array.isArray(value.entries) ||
      value.entries.length > MAX_SEARCH_RESULTS || typeof value.truncated !== "boolean" ||
      typeof value.scannedEntries !== "number" || !Number.isSafeInteger(value.scannedEntries)) {
    return false;
  }
  return value.scannedEntries >= value.entries.length &&
    value.scannedEntries <= MAX_REPORTED_SCANNED_ENTRIES &&
    value.entries.every(isValidSearchEntry);
}

function containsBinaryControls(value: string): boolean {
  for (const character of value) {
    const codePoint = character.codePointAt(0)!;
    if ((codePoint < 0x20 && codePoint !== 0x09 && codePoint !== 0x0a && codePoint !== 0x0d) ||
        codePoint === 0x7f) {
      return true;
    }
  }
  return false;
}

/** Reject malformed IPC previews, including impossible budget/counter states. */
export function isValidPcFilePreviewResult(
  value: unknown,
  expectedRelativePath: string,
): value is PcFilePreviewResult {
  if (!isValidPcRelativePath(expectedRelativePath) || !isRecord(value) ||
      typeof value.content !== "string" || containsBinaryControls(value.content) ||
      typeof value.truncated !== "boolean" ||
      typeof value.bytesRead !== "number" || !Number.isSafeInteger(value.bytesRead) ||
      typeof value.sessionBytesUsed !== "number" || !Number.isSafeInteger(value.sessionBytesUsed) ||
      value.sessionBytesLimit !== MAX_SESSION_PREVIEW_BYTES ||
      typeof value.previewRequestsUsed !== "number" || !Number.isSafeInteger(value.previewRequestsUsed) ||
      value.previewRequestsLimit !== MAX_PREVIEW_REQUESTS) {
    return false;
  }

  const actualBytes = utf8ByteLength(value.content);
  return value.bytesRead >= 0 && value.bytesRead <= MAX_PREVIEW_BYTES && value.bytesRead === actualBytes &&
    value.sessionBytesUsed >= value.bytesRead && value.sessionBytesUsed <= MAX_SESSION_PREVIEW_BYTES &&
    value.previewRequestsUsed >= 1 && value.previewRequestsUsed <= MAX_PREVIEW_REQUESTS;
}
