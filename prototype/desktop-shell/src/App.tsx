import { useCallback, useEffect, useRef, useState, type ChangeEvent, type FormEvent, type KeyboardEvent } from "react";
import { RuntimeFailureNotice } from "./RuntimeFailureNotice";
import { DiagnosticHealthFinding } from "./DiagnosticHealthFinding";
import { DiagnosticIncidentHistory } from "./DiagnosticIncidentHistory";
import { AsyncApplicationErrorMonitor } from "./AsyncApplicationErrorMonitor";
import { NativePanicRecoveryNotice } from "./NativePanicRecoveryNotice";
import { StartupHealthCheckNotice } from "./StartupHealthCheckNotice";
import { getDiagnosticHealthCode } from "./diagnosticErrors";
import { isCurrentAsyncRequest } from "./asyncRequestGuard";
import { withDiagnosticTimeout } from "./startupDiagnostics";
import { getAudioInputDiagnosticFinding, getAudioOutputDiagnosticFinding } from "./audioInputDiagnostics";
import { buildCompanionSystemPrompt } from "./companionPrompt";
import { getCustomPersonalityDirtyFields, buildCustomPersonalityInstructions, previewCustomPersonalityInstructions, DEFAULT_CUSTOM_PERSONALITY_DRAFT, type CustomPersonalityDraft } from "./customPersonalityBuilder";
import { resolveReplyLanguagePreference, type RegionPreference, type ReplyLanguagePreference } from "./regionLanguage";
import { persistCompanionSettingsCandidate, persistConversationCompanionMap, persistConversationCompanionSelection, reassignDeletedConversationCompanion, reconcileConversationCompanionMap, removeConversationCompanion, resolveConversationCompanion, setConversationCompanion } from "./conversationCompanions";
import { buildLocalGreeting, getGreetingTemplate, renderGreetingTemplate, type CompanionGreetingTemplate, type GreetingDaypart, type GreetingLanguage } from "./companionGreeting";
import { PcControlSettingsPanel } from "./PcControlSettings";
import { PcActionConfirmationPanel } from "./PcActionConfirmationPanel";
import { appendFilePreviewToDraft } from "./filePreviewSharing";
import { compareBenchmarkModelReports, compareBenchmarkReports, summarizeBenchmarkComparison } from "./benchmarkComparison";
import { getBenchmarkComparisonRange } from "./benchmarkComparisonView";
import { filterAndSortBenchmarkHistory, getBenchmarkHistoryComparisonEligibility, hasBenchmarkHistoryComparisonIdentity, reconcileBenchmarkComparisonSelections, type BenchmarkHistorySort } from "./benchmarkHistoryView";
import { Channel, invoke } from "@tauri-apps/api/core";
import { register as registerGlobalShortcut, unregister as unregisterGlobalShortcut } from "@tauri-apps/plugin-global-shortcut";
import { AWARENESS_SHORTCUT_CHOICES, DEFAULT_AWARENESS_SHORTCUT, getAwarenessShortcutChoice, normalizeAwarenessShortcutId, type AwarenessShortcutId } from "./awarenessShortcut";
import { auditCustomThemeContrast, buildCustomThemeTokens, CUSTOM_THEME_STORAGE_KEY, exportCustomThemes, mergeImportedCustomThemes, parseCustomThemeImport, CUSTOM_THEME_TOKEN_NAMES, getAccentTextColour, hasAccessibleAccentText, normalizeHex, parseCustomThemes, validateCustomTheme, type CustomTheme } from "./appearanceThemes";
import { open, save } from "@tauri-apps/plugin-dialog";
import { disable as disableAutostart, enable as enableAutostart, isEnabled as isAutostartEnabled } from "@tauri-apps/plugin-autostart";

type BackendState = "checking" | "connected" | "error";
type LiveSystemMetrics = {
  capturedAtUnixMillis: number; cpuStatus: string; cpuUsagePercent: number | null; cpuCoreUsagePercent: number[];
  totalMemoryBytes: number; usedMemoryBytes: number; availableMemoryBytes: number;
  processMemory: { status: string; residentBytes: number | null; virtualBytes: number | null };
  networkStatus: string; networkInterfaceCount: number; downloadBytesPerSecond: number | null; uploadBytesPerSecond: number | null;
  processDiskIoStatus: string; processReadBytesPerSecond: number | null; processWriteBytesPerSecond: number | null;
  battery: { status: string; batteryCount: number; chargePercent: number | null; state: string };
  systemDiskStatus: string; systemDiskCount: number; systemDiskReadBytesPerSecond: number | null; systemDiskWriteBytesPerSecond: number | null;
  storageStatus: string; storageVolumes: { label: string; totalBytes: number; availableBytes: number; usedPercent: number | null; status: string }[];
  gpu: { status: string; adapterCount: number; adapters: { label: string; status: string; utilizationPercent: number | null; memoryUsedBytes: number | null; memoryTotalBytes: number | null; memoryUtilizationPercent: number | null; memoryKind: string; source: string }[]; limitations: string };
};
type ThemeId = string;
type AppearanceMode = "system" | "light" | "dark";
type TextSize = "standard" | "large" | "largest";
type InterfaceDensity = "comfortable" | "compact";
const APPEARANCE_THEMES: { id: ThemeId; name: string; description: string; swatch: string; preview: Record<string, string> }[] = [
  { id: "sunday-green", name: "Sunday Green", description: "Calm, modern and distinctly midSunday", swatch: "#176b45", preview: { "--app-bg": "#0d1410", "--sidebar-bg": "#0f1712", "--panel": "#131d17", "--surface": "#151f19", "--text-main": "#edf4ee", "--muted": "#829287", "--line": "rgba(207,230,212,.1)", "--green": "#a9e6b7", "--on-accent": "#142219" } },
  { id: "midnight-blue", name: "Midnight Blue", description: "Deep navy with cool blue highlights", swatch: "#315b9a", preview: { "--app-bg": "#0d1420", "--sidebar-bg": "#0e1624", "--panel": "#151f30", "--surface": "#19263a", "--text-main": "#edf3ff", "--muted": "#8799b4", "--line": "rgba(190,211,244,.13)", "--green": "#8dbbfa", "--on-accent": "#10213b" } },
  { id: "lavender-dream", name: "Lavender Dream", description: "Soft lavender with gentle purple accents", swatch: "#8064b5", preview: { "--app-bg": "#171321", "--sidebar-bg": "#1b1627", "--panel": "#211a2e", "--surface": "#292137", "--text-main": "#f4effb", "--muted": "#a497b5", "--line": "rgba(220,203,244,.13)", "--green": "#c0a8f1", "--on-accent": "#241a35" } },
  { id: "rose-blossom", name: "Rose Blossom", description: "Warm blush and rose accents", swatch: "#c05a7a", preview: { "--app-bg": "#1c1218", "--sidebar-bg": "#22151c", "--panel": "#291b23", "--surface": "#32212b", "--text-main": "#fff0f4", "--muted": "#b49aa5", "--line": "rgba(246,205,220,.14)", "--green": "#f0a2bc", "--on-accent": "#351b27" } },
  { id: "warm-sand", name: "Warm Sand", description: "Cream, beige and understated warmth", swatch: "#94734e", preview: { "--app-bg": "#1b1813", "--sidebar-bg": "#221d16", "--panel": "#292319", "--surface": "#332b20", "--text-main": "#f8f1e5", "--muted": "#b2a48e", "--line": "rgba(235,218,187,.14)", "--green": "#d4b58b", "--on-accent": "#302416" } },
];
const LIGHT_APPEARANCE_PREVIEWS: Record<string, Record<string, string>> = {
  "sunday-green": { "--app-bg": "#f4f7f4", "--sidebar-bg": "#e9efe9", "--panel": "#ffffff", "--surface": "#f7faf7", "--text-main": "#1d2b22", "--muted": "#66776b", "--line": "rgba(30,65,42,.16)" },
  "midnight-blue": { "--app-bg": "#f2f6fc", "--sidebar-bg": "#e7eef8", "--panel": "#ffffff", "--surface": "#f7f9fd", "--text-main": "#1c2a40", "--muted": "#62748d", "--line": "rgba(35,67,112,.16)" },
  "lavender-dream": { "--app-bg": "#f8f5fc", "--sidebar-bg": "#eee8f7", "--panel": "#ffffff", "--surface": "#fbf9fe", "--text-main": "#30253d", "--muted": "#766987", "--line": "rgba(87,61,125,.16)" },
  "rose-blossom": { "--app-bg": "#fff5f7", "--sidebar-bg": "#f7e8ed", "--panel": "#ffffff", "--surface": "#fff9fa", "--text-main": "#39232c", "--muted": "#896b77", "--line": "rgba(137,59,87,.16)" },
  "warm-sand": { "--app-bg": "#faf7f0", "--sidebar-bg": "#f0e9dc", "--panel": "#fffdf8", "--surface": "#fffaf1", "--text-main": "#352d22", "--muted": "#82735f", "--line": "rgba(101,80,57,.17)" },
};
type Section = "chat" | "characters" | "settings";
type Message = { id: number; role: "user" | "assistant" | "system"; text: string };
type ProfileSampleMessage = { id: number; role: "user" | "assistant"; content: string };
type RuntimeStartupMemoryReport = { status: string; startupDurationMs: number; initialResidentBytes: number | null; initialVirtualBytes: number | null; peakResidentBytes: number | null; peakVirtualBytes: number | null; peakResidentGrowthBytes: number | null; peakVirtualGrowthBytes: number | null; sampleCount: number; samplingIntervalMs: number; capturedAtUnixSeconds: number };
type RuntimeSessionSnapshot = { modelFileSizeBytes: number | null; contextTokens: number; cpuThreads: number | null; uptimeSeconds: number };
type RuntimeStatusSnapshot = { status: string; detail: string | null; startupMemory: RuntimeStartupMemoryReport | null; session: RuntimeSessionSnapshot | null; usage: { completedGenerations: number; cancelledGenerations: number; failedGenerations: number; totalGenerationDurationMs: number; totalResponseBytes: number; lastGenerationAtUnixSeconds: number | null } };
type RuntimeProcessMemorySnapshot = { status: string; residentBytes: number | null; virtualBytes: number | null };
type BenchmarkProgress = {
  status: string;
  caseId: string | null;
  category: string | null;
  currentRun: number;
  totalRuns: number;
  completedRuns: number;
  isWarmup: boolean;
  message: string;
};
type BenchmarkMetricSummary = { sampleCount: number; minimum: number; median: number; maximum: number };
type BenchmarkCaseSummary = {
  caseId: string;
  measuredRuns: number;
  generationDurationMs: BenchmarkMetricSummary;
  firstContentLatencyMs: BenchmarkMetricSummary | null;
  endToEndOutputTokensPerSecondMilli: BenchmarkMetricSummary | null;
  peakResidentBytes: number | null;
  peakVirtualBytes: number | null;
  samplesWithoutTokenUsage: number;
};
type BenchmarkRunReport = {
  status: string;
  suiteVersion: string;
  startedAtUnixSeconds: number;
  completedAtUnixSeconds: number;
  options: { warmupRunsPerCase: number; measuredRunsPerCase: number };
  totalRuns: number;
  completedRuns: number;
  contextTokens: number;
  cpuThreads: number | null;
  modelFileSizeBytes: number | null;
  environment: BenchmarkEnvironment;
  modelSha256: string | null;
  runtimeSha256: string | null;
  samples: { caseId: string; isWarmup: boolean; generationDurationMs: number; firstContentLatencyMs: number | null; completionTokens: number | null; peakResidentBytes: number | null; peakVirtualBytes: number | null }[];
  summaries: BenchmarkCaseSummary[];
};

type BenchmarkEnvironment = { osName:string|null; osVersion:string|null; architecture:string; cpuBrand:string|null; logicalProcessors:number|null; physicalCores:number|null; totalMemoryBytes:number|null; gpu:GpuDetection|null };
type BenchmarkHistoryEntry = { id:number; environment:BenchmarkEnvironment|null; cpuThreads:number|null; status:string; suiteVersion:string; startedAtUnixSeconds:number; completedAtUnixSeconds:number; options:{warmupRunsPerCase:number;measuredRunsPerCase:number}; totalRuns:number; completedRuns:number; contextTokens:number; modelFileSizeBytes:number|null; modelSha256:string|null; runtimeSha256:string|null; summaries:BenchmarkCaseSummary[] };
type RuntimeGenerationMemoryReport = {
  status: string;
  firstContentLatencyMs: number | null;
  generationDurationMs: number;
  responseCharacters: number;
  promptTokens: number | null;
  completionTokens: number | null;
  totalTokens: number | null;
  observedOutputTokensPerSecondMilli: number | null;
  before: RuntimeProcessMemorySnapshot;
  after: RuntimeProcessMemorySnapshot;
  residentDeltaBytes: number | null;
  virtualDeltaBytes: number | null;
  capturedAtUnixSeconds: number;
  peakStatus: string;
  peakResidentBytes: number | null;
  peakVirtualBytes: number | null;
  peakSampleCount: number;
  samplesDuringGeneration: number;
  samplingIntervalMs: number;
};
type HardwareDisk = { mountPoint: string; totalBytes: number; availableBytes: number; freePercent: number; status: "healthy" | "low" | "critical" | "unknown" };
type GpuMemorySegment = { budgetBytes: number; currentUsageBytes: number; availableForReservationBytes: number; currentReservationBytes: number };
type GpuMemoryBudget = { status: string; nodeIndex: number; local: GpuMemorySegment | null; localErrorCode: number | null; nonLocal: GpuMemorySegment | null; nonLocalErrorCode: number | null };
type GpuAdapter = { name: string; vendorId: number; deviceId: number; dedicatedVideoMemoryBytes: number; dedicatedSystemMemoryBytes: number; sharedSystemMemoryBytes: number; isSoftware: boolean; memoryBudget: GpuMemoryBudget };
type GpuDetection = { status: string; adapters: GpuAdapter[] };
type GpuMemoryHeadroomAssessment = { status: string; assessedAdapterCount: number; adaptersWithLocalBudget: number; adaptersWithCriticalHeadroom: number; adaptersWithConstrainedHeadroom: number; adaptersWithReportedHeadroom: number; lowestAvailableForReservationBytes: number | null; lowestHeadroomPercent: number | null; limitations: string };
type HardwareSnapshot = {
  capturedAtUnixSeconds: number;
  osName: string | null; osVersion: string | null; architecture: string;
  cpuModel: string | null; cpuInstructionSets: { status: string; features: string[] }; logicalCoreCount: number; physicalCoreCount: number | null;
  totalMemoryBytes: number; availableMemoryBytes: number; modelStorage: { status: string; mountPoint: string | null; availableBytes: number | null; freePercent: number | null; volumeStatus: string | null }; processMemory: { status: string; residentBytes: number | null; virtualBytes: number | null }; disks: HardwareDisk[];
  gpu: GpuDetection;
  gpuMemoryHeadroom: GpuMemoryHeadroomAssessment;
  assessment: { suggestedMode: string; memoryTier: string; rationale: string; currentMemoryPressure: boolean; limitations: string };
};
type EngineSettings = { executablePath: string; modelPath: string; contextTokens: number; cpuThreads: number | null; maxTokens: number; temperature: number; topP: number };
type LocalModel = { id: string; displayName: string; filePath: string; sizeBytes: number; sha256: string; source: string; license: string; addedAt: number };
type SpeechModelDescriptor = { id: string; displayName: string; filename: string; downloadUrl: string; sizeBytes: number; sha256: string; license: string; source: string; sourceRevision: string; languages: string; resourceTier: string; description: string };
type SpeechModel = { id: string; displayName: string; filePath: string; managedDirectory: string; sizeBytes: number; sha256: string; source: string; sourceRevision: string; license: string; languages: string; origin: string; addedAt: number };
type SpeechModelCatalogSnapshot = { storageDirectory: string; selectedModelId: string | null; models: SpeechModel[]; availableModels: SpeechModelDescriptor[] };
type SpeechModelDownloadStatus = { status: string; modelId: string | null; downloadedBytes: number; totalBytes: number; percent: number; detail: string };
type SpeechModelVerification = { valid: boolean; status: string; detail: string };
type AudioCaptureStatus = { status: string; sessionId: number | null; sampleCount: number; sampleRateHz: number | null; channels: number | null; audioReady: boolean; message: string | null };
type VoiceConversationCaptureStatus = { status: string; sampleRateHz: number | null; channels: number | null; completedSegments: number; message: string | null; transcriptionStatus: string; transcript: string | null; transcriptionError: string | null };
type SpeechOutputStatus = { status: string; detail: string };
type SpeechOutputVoice = { id: string; name: string; language: string | null };
type AudioInputDevice = { deviceId: string | null; name: string; isDefault: boolean };
type AudioDeviceInventory = { status: string; devices: AudioInputDevice[]; audioCaptured: boolean };
type SpeechTranscription = { text: string; languageHint: string | null; engine: string; sampleRateHz: number; inputDurationMs: number };
type ModelVerification = { valid: boolean; status: string; detail: string };
type ModelAuditReport = { total: number; verified: number; attention: number; results: { modelId: string; displayName: string; verification: ModelVerification }[] };
type SetupFileCheck = { status: string; detail: string };
type LocalSetupReadiness = { executable: SetupFileCheck; model: SetupFileCheck };
type DiskSpaceCheck = { status: string; totalBytes: number | null; availableBytes: number | null; detail: string };
function getDiagnosticStorageSummary(volume: DiskSpaceCheck) {
  if (volume.totalBytes === null || volume.availableBytes === null || !Number.isFinite(volume.totalBytes) || !Number.isFinite(volume.availableBytes) || volume.totalBytes <= 0 || volume.availableBytes < 0) return null;
  const availableBytes = Math.min(volume.availableBytes, volume.totalBytes);
  const usedPercent = Math.round(((volume.totalBytes - availableBytes) / volume.totalBytes) * 100);
  return { label: `${(availableBytes / 1024 ** 3).toFixed(1)} GiB available of ${(volume.totalBytes / 1024 ** 3).toFixed(1)} GiB · ${usedPercent}% used`, usedPercent };
}
function DiagnosticStorageMeter({ volume }: { volume: DiskSpaceCheck }) {
  const summary = getDiagnosticStorageSummary(volume);
  if (!summary) return null;
  return <div className="diagnostic-storage-meter" aria-hidden="true"><span style={{ width: `${summary.usedPercent}%` }} /></div>;
}
type DiagnosticsSnapshot = { appVersion: string; operatingSystem: string; architecture: string; checkedAtUnixSeconds: number; database: { status: string; schemaVersion: number; detail: string }; modelCount: number | null; runtimeStatus: string; serverExecutable: SetupFileCheck; modelFile: ModelVerification; appDataVolume: DiskSpaceCheck; modelVolume: DiskSpaceCheck; audioInput: { status: string; detail: string }; audioOutput: { status: string; detail: string }; memory: { status: string; totalBytes: number; availableBytes: number; detail: string } };
type DiagnosticFinding = { id: string; title: string; level: "attention" | "info"; message: string; code?: string; actionLabel?: string; actionTarget?: "local-ai-settings" | "model-library-settings" };
function getDiagnosticFindings(snapshot: DiagnosticsSnapshot): DiagnosticFinding[] {
  const findings: DiagnosticFinding[] = [];
  if (snapshot.database.status !== "healthy") {
    findings.push({ id: "database", title: "Conversation database", level: "attention", message: snapshot.database.detail, code: getDiagnosticHealthCode("database") ?? undefined });
  }
  const audioInputFinding = getAudioInputDiagnosticFinding(snapshot.audioInput);
  if (audioInputFinding) findings.push(audioInputFinding);
  const audioOutputFinding = getAudioOutputDiagnosticFinding(snapshot.audioOutput);
  if (audioOutputFinding) findings.push(audioOutputFinding);
  if (snapshot.serverExecutable.status !== "ready") {
    const configured = snapshot.serverExecutable.status !== "not_configured";
    findings.push({ id: "server", title: "Local server executable", level: configured ? "attention" : "info", message: configured ? snapshot.serverExecutable.detail : "No server executable is configured yet. Choose a compatible llama-server file in Local AI settings when you are ready to set up offline chat.", code: configured ? getDiagnosticHealthCode("server") ?? undefined : undefined, actionLabel: "Open Local AI settings", actionTarget: "local-ai-settings" });
  }
  if (!snapshot.modelFile.valid) {
    const configured = snapshot.modelFile.status !== "not_configured";
    findings.push({ id: "model", title: "Configured GGUF model", level: configured ? "attention" : "info", message: configured ? snapshot.modelFile.detail : "No GGUF model is configured yet. Select a model in Local AI settings to enable local inference.", code: configured ? getDiagnosticHealthCode("model") ?? undefined : undefined, actionLabel: "Open Local AI settings", actionTarget: "local-ai-settings" });
  }
  for (const [id, title, volume] of [
    ["app-storage", "App-data storage", snapshot.appDataVolume],
    ["model-storage", "Model storage", snapshot.modelVolume],
  ] as const) {
    if (volume.status === "critical" || volume.status === "low") {
      findings.push({ id, title, level: "attention", message: volume.detail, code: getDiagnosticHealthCode(id) ?? undefined });
    } else if (volume.status === "unavailable") {
      findings.push({ id, title, level: "info", message: volume.detail });
    }
  }
  if (snapshot.memory.status === "critical" || snapshot.memory.status === "low") {
    findings.push({ id: "memory", title: "Available system memory", level: "attention", message: snapshot.memory.detail, code: getDiagnosticHealthCode("memory") ?? undefined });
  }
  if (snapshot.modelCount === null) {
    findings.push({ id: "catalogue", title: "Local model catalogue", level: "info", message: "The registered model count could not be read during this check.", actionLabel: "Open model library", actionTarget: "model-library-settings" });
  }
  return findings;
}

type GgufMetadata = { formatVersion:number; fileSizeBytes:number; tensorCount:number; metadataEntryCount:number; architecture:string|null; modelName:string|null; fileTypeCode:number|null; fileTypeDescription:string|null; parameterCount:number|null; contextLength:number|null; blockCount:number|null; embeddingLength:number|null; attentionHeadCount:number|null; attentionKvHeadCount:number|null; attentionKeyLength:number|null; attentionValueLength:number|null; ropeDimensionCount:number|null; expertCount:number|null; expertUsedCount:number|null; quantizationVersion:number|null; alignment:number|null };
type TensorStorageAnalysis = { status:string; tensorCount:number; analysedTensorCount:number; unknownSizeTensorCount:number; knownPayloadBytes:number; tensorElementCount:number; reportedParameterCount:number|null; parameterCountStatus:string; dataStartOffset:number; alignment:number; types:{ typeCode:number; typeName:string; tensorCount:number; knownPayloadBytes:number; unknownSizeTensorCount:number }[]; note:string };
type KvCacheEstimate = { status:string; contextTokens:number; bytesPerElement:number; keyCacheBytes:number|null; valueCacheBytes:number|null; totalBytes:number|null; reportedContextLength:number|null; contextLimitStatus:string; contextLimitNote:string; assumptions:string };
type ModelMemoryEvidence = { resourceAdvisory: { level:string; title:string; guidance:string }; status:string; architecture:string|null; modelFileSizeBytes:number; tensorAnalysisStatus:string; knownTensorPayloadBytes:number; unknownSizeTensorCount:number; contextTokens:number; reportedContextLength:number|null; contextLimitStatus:string; contextLimitNote:string; kvCacheEstimateBytes:number|null; knownModelMemoryComponentsBytes:number|null; knownModelMemoryComponentsPercentOfAvailableRam:number|null; knownModelMemoryComponentsStatus:string; knownModelMemoryComponentsExplanation:string; totalSystemMemoryBytes:number; availableSystemMemoryBytes:number; kvCachePercentOfAvailableMemory:number|null; gpuMemoryContext:{ inventoryStatus:string; physicalAdapterCount:number; headroomStatus:string; adaptersWithLocalBudget:number; adaptersWithCriticalHeadroom:number; adaptersWithConstrainedHeadroom:number; adaptersWithReportedHeadroom:number; lowestAvailableForReservationBytes:number|null; lowestHeadroomPercent:number|null }; explanation:string; limitations:string };
type ConversationSummary = { id: number; title: string; createdAt: number; updatedAt: number };
type StoredMessage = { id: number; conversationId: number; role: "user" | "assistant"; content: string; createdAt: number };
type SavedMemory = { id: number; content: string; createdAt: number; updatedAt: number };
type UserProfile = { preferredName: string; useName: boolean };
const DEFAULT_USER_PROFILE: UserProfile = { preferredName: "", useName: false };
type AwarenessSettings = { enabled: boolean; learnConversations: boolean; learnSearches: boolean; useInChat: boolean; excludedCategories: string[] };
type AwarenessSuggestion = { id: number; content: string; category: string; sourceType: string; knowledgeType: string; confidence: number; sourceRecordId: number | null; createdAt: number };
type AwarenessItem = { id: number; content: string; category: string; sourceType: string; knowledgeType: string; confidence: number; sourceRecordId: number | null; createdAt: number; updatedAt: number };
type AwarenessHistoryEntry = { id: number; eventType: string; awarenessItemId: number | null; category: string | null; occurredAt: number };
type AwarenessActivityEntry = { id: number; sourceType: string; sourceRecordId: number | null; activityType: string; awarenessItemId: number | null; occurredAt: number };
type AwarenessSuppression = { category: string | null; sourceType: string; createdAt: number };
const DEFAULT_AWARENESS_SETTINGS: AwarenessSettings = { enabled: false, learnConversations: false, learnSearches: false, useInChat: false, excludedCategories: [] };
const AWARENESS_CATEGORIES = ["interests", "preferences", "communication", "projects", "goals", "other"];
type CompanionProfile = { id: string; name: string; instructions: string; personalityDraft?: CustomPersonalityDraft };
type CompanionSettings = { schemaVersion: number; companionNickname: string; selectedPersonality: string; regionPreference: RegionPreference; replyLanguagePreference: ReplyLanguagePreference; customInstructions: string; profiles: CompanionProfile[]; greetingTemplates: CompanionGreetingTemplate[]; firstLaunchGreetingShown: boolean };
const CONVERSATION_COMPANION_STORAGE_KEY = "midsunday-conversation-companions-v1";
type ConversationCompanionMap = Record<string, string>;

type ConversationOrganization = { pinned: number[]; archived: number[] };
const CONVERSATION_ORGANIZATION_KEY = "midsunday-conversation-organization-v1";
function loadConversationOrganization(): ConversationOrganization {
  try {
    const value: unknown = JSON.parse(localStorage.getItem(CONVERSATION_ORGANIZATION_KEY) ?? "{}");
    if (!value || typeof value !== "object") return { pinned: [], archived: [] };
    const record = value as { pinned?: unknown; archived?: unknown };
    const clean = (items: unknown) => Array.isArray(items) ? [...new Set(items.filter((item): item is number => Number.isSafeInteger(item) && item > 0))] : [];
    return { pinned: clean(record.pinned), archived: clean(record.archived) };
  } catch { return { pinned: [], archived: [] }; }
}
function saveConversationOrganization(value: ConversationOrganization) {
  try { localStorage.setItem(CONVERSATION_ORGANIZATION_KEY, JSON.stringify(value)); return true; }
  catch { return false; }
}

function loadConversationCompanions(): ConversationCompanionMap {
  try {
    const parsed: unknown = JSON.parse(localStorage.getItem(CONVERSATION_COMPANION_STORAGE_KEY) ?? "{}");
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) return {};
    return Object.fromEntries(Object.entries(parsed).filter(([key, value]) => /^\d+$/.test(key) && typeof value === "string" && value.length <= 128));
  } catch { return {}; }
}
function saveConversationCompanions(value: ConversationCompanionMap) {
  try { localStorage.setItem(CONVERSATION_COMPANION_STORAGE_KEY, JSON.stringify(value)); return true; }
  catch { return false; }
}

const DEFAULT_COMPANION_SETTINGS: CompanionSettings = { schemaVersion: 1, companionNickname: "Sunday", selectedPersonality: "best-friend", regionPreference: "auto", replyLanguagePreference: "region-default", customInstructions: "", profiles: [], greetingTemplates: [], firstLaunchGreetingShown: false };

const MAX_HISTORY_MESSAGES = 64;
const MAX_HISTORY_MESSAGE_BYTES = 32_768;
const MAX_HISTORY_TOTAL_BYTES = 131_072;
const MAX_PROMPT_BYTES = 32_768;
const MAX_SYSTEM_PROMPT_BYTES = 8_192;

function normalizeBatteryState(value: string): string {
  const allowed = ["charging", "discharging", "empty", "full", "paused", "unknown", "mixed", "not_present", "unavailable"];
  return allowed.includes(value) ? value : "unavailable";
}

function normalizeNetworkState(value: string): string {
  const allowed = ["detected", "warming_up", "unavailable"];
  return allowed.includes(value) ? value : "unavailable";
}

function normalizeStorageState(value: string): string {
  const allowed = ["healthy", "low", "critical", "unknown"];
  return allowed.includes(value) ? value : "unknown";
}

function normalizeSystemDiskState(value: string): string {
  const allowed = ["detected", "warming_up", "no_disks", "unavailable"];
  return allowed.includes(value) ? value : "unavailable";
}

function normalizeProcessDiskIoState(value: string): string {
  const allowed = ["detected", "warming_up", "unavailable"];
  return allowed.includes(value) ? value : "unavailable";
}

function normalizeCpuState(value: string): string {
  const allowed = ["detected", "warming_up", "unavailable"];
  return allowed.includes(value) ? value : "unavailable";
}

function normalizeProcessMemoryState(value: string): string {
  const allowed = ["detected", "unavailable"];
  return allowed.includes(value) ? value : "unavailable";
}

function normalizeGpuState(value: string): string {
  const allowed = ["detected", "partial", "software_only", "warming_up", "no_adapters", "unsupported_platform", "unsupported_driver", "unavailable"];
  return allowed.includes(value) ? value : "unavailable";
}

type BoundedHistoryResult = { messages: Array<{ role: "user" | "assistant"; content: string }>; estimatedTokens: number; budgetTokens: number; contextTokens: number };
function estimateTokensFromBytes(byteLength: number) { return Math.ceil(Math.max(0, byteLength) / 3); }
function buildBoundedHistory(messages: Message[], contextTokens: number, maxOutputTokens: number, systemPromptBytes: number, currentPromptBytes: number): BoundedHistoryResult {
  const encoder = new TextEncoder();
  const safeContext = Math.max(256, Math.min(131_072, Math.floor(Number.isFinite(contextTokens) ? contextTokens : 2048)));
  const fixedTokens = estimateTokensFromBytes(systemPromptBytes) + estimateTokensFromBytes(currentPromptBytes) + Math.max(16, Math.min(4096, Number.isFinite(maxOutputTokens) ? maxOutputTokens : 512)) + 128;
  const availableTokens = Math.max(0, safeContext - fixedTokens);
  const budgetTokens = Math.min(Math.floor(safeContext * 0.65), Math.floor(availableTokens * 0.8));
  const selected: Array<{ role: "user" | "assistant"; content: string }> = [];
  let totalBytes = 0;
  let estimatedTokens = 0;
  const byteBudget = Math.min(MAX_HISTORY_TOTAL_BYTES, budgetTokens * 4);
  for (const message of [...messages].reverse()) {
    if (message.role !== "user" && message.role !== "assistant") continue;
    if (!message.text.trim()) continue;
    const byteLength = encoder.encode(message.text).byteLength;
    const messageTokens = estimateTokensFromBytes(byteLength);
    if (byteLength > MAX_HISTORY_MESSAGE_BYTES || messageTokens > budgetTokens) continue;
    if (totalBytes + byteLength > byteBudget || estimatedTokens + messageTokens > budgetTokens) continue;
    selected.push({ role: message.role, content: message.text });
    totalBytes += byteLength;
    estimatedTokens += messageTokens;
    if (selected.length >= MAX_HISTORY_MESSAGES) break;
  }
  return { messages: selected.reverse(), estimatedTokens, budgetTokens, contextTokens: safeContext };
}

type AwarenessCaptureStatus = { status:string; speechActive:boolean; speechStarts:number; speechEnds:number; sampleRateHz:number|null; channels:number|null; message:string|null };
type VoiceModePreferences = {
  microphonePrivacyEnabled: boolean;
  awarenessEnabled: boolean;
  voiceConversationEnabled: boolean;
  pushToTalkEnabled: boolean;
};
const VOICE_MODE_STORAGE_KEY = "midsunday-voice-mode-preferences-v1";
const AWARENESS_SHORTCUT_STORAGE_KEY = "midsunday-awareness-shortcut-v1";
function loadAwarenessShortcutPreference(): AwarenessShortcutId {
  try { return normalizeAwarenessShortcutId(window.localStorage.getItem(AWARENESS_SHORTCUT_STORAGE_KEY)); }
  catch { return DEFAULT_AWARENESS_SHORTCUT; }
}
const DEFAULT_VOICE_MODE_PREFERENCES: VoiceModePreferences = {
  microphonePrivacyEnabled: false,
  awarenessEnabled: false,
  voiceConversationEnabled: false,
  pushToTalkEnabled: false,
};
function loadVoiceModePreferences(): VoiceModePreferences {
  try {
    const parsed: unknown = JSON.parse(window.localStorage.getItem(VOICE_MODE_STORAGE_KEY) ?? "null");
    if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) return DEFAULT_VOICE_MODE_PREFERENCES;
    const value = parsed as Partial<VoiceModePreferences>;
    return {
      microphonePrivacyEnabled: value.microphonePrivacyEnabled === true,
      awarenessEnabled: value.awarenessEnabled === true,
      voiceConversationEnabled: value.voiceConversationEnabled === true,
      pushToTalkEnabled: value.pushToTalkEnabled === true,
    };
  } catch {
    return DEFAULT_VOICE_MODE_PREFERENCES;
  }
}

const personalities = [
  { id: "best-friend", name: "Best friend", detail: "Easygoing, honest and supportive", mark: "B" },
  { id: "girlfriend", name: "Girlfriend", detail: "Affectionate, playful and caring", mark: "♡" },
  { id: "boyfriend", name: "Boyfriend", detail: "Caring, reassuring and playful", mark: "♡" },
  { id: "mentor", name: "Mentor", detail: "Thoughtful guidance and perspective", mark: "M" },
  { id: "professional", name: "Professional", detail: "Focused, clear and organised", mark: "P" },
  { id: "custom", name: "Custom character", detail: "Shape a companion of your own", mark: "+" },
];

export default function App() {
  const [backendState, setBackendState] = useState<BackendState>("checking");
  const [backendMessage, setBackendMessage] = useState("Checking the local Rust core…");
  const [section, setSection] = useState<Section>("chat");
  const [voicePreferences, setVoicePreferences] = useState<VoiceModePreferences>(() => loadVoiceModePreferences());
  const [nativePrivacyGateReady, setNativePrivacyGateReady] = useState(false);
  const [privacyGateNotice, setPrivacyGateNotice] = useState("Synchronizing microphone privacy with the local core…");
  const [companionSettings, setCompanionSettings] = useState<CompanionSettings>(DEFAULT_COMPANION_SETTINGS);
  const companionSettingsSavedRef = useRef<CompanionSettings>(DEFAULT_COMPANION_SETTINGS);
  const [companionLoaded, setCompanionLoaded] = useState(false);
  const [companionLoadSucceeded, setCompanionLoadSucceeded] = useState(false);
  const [conversationHistoryLoaded, setConversationHistoryLoaded] = useState(false);
  const [hasConversationHistory, setHasConversationHistory] = useState(false);
  const firstLaunchGreetingClaimRef = useRef(false);
  const [companionNotice, setCompanionNotice] = useState("");
  const [greetingEditorPersonality, setGreetingEditorPersonality] = useState("best-friend");
  const [greetingEditorLanguage, setGreetingEditorLanguage] = useState<GreetingLanguage>("en");
  const [greetingEditorDaypart, setGreetingEditorDaypart] = useState<GreetingDaypart>("morning");
  const [greetingTitleDraft, setGreetingTitleDraft] = useState("");
  const [greetingSubtitleDraft, setGreetingSubtitleDraft] = useState("");
  const [newProfileName, setNewProfileName] = useState("");
  const [newProfileDraft, setNewProfileDraft] = useState<CustomPersonalityDraft>(DEFAULT_CUSTOM_PERSONALITY_DRAFT);
  const [profileSampleMessages, setProfileSampleMessages] = useState<ProfileSampleMessage[]>([]);
  const [profileSampleTitle, setProfileSampleTitle] = useState("");
  const [profileSampleError, setProfileSampleError] = useState("");
  const [profileSampleBusy, setProfileSampleBusy] = useState(false);
  const [profileDraftName, setProfileDraftName] = useState("");
  const [profileDraftInstructions, setProfileDraftInstructions] = useState("");
  const [profilePersonalityDraft, setProfilePersonalityDraft] = useState<CustomPersonalityDraft>(DEFAULT_CUSTOM_PERSONALITY_DRAFT);
  const [profileDraftIsLegacy, setProfileDraftIsLegacy] = useState(false);
  const personality = companionSettings.selectedPersonality;
  const customPersonality = companionSettings.customInstructions;
  const selectedCustomProfile = companionSettings.profiles.find((profile) => personality === "profile:" + profile.id) ?? null;
  const dirtyProfileFields = getCustomPersonalityDirtyFields(selectedCustomProfile, {
    name: profileDraftName,
    instructions: profileDraftInstructions,
    personalityDraft: profilePersonalityDraft,
  });
  const profileHasUnsavedChanges = dirtyProfileFields.length > 0;
  const greetingEditorTemplate = getGreetingTemplate(companionSettings.greetingTemplates ?? [], greetingEditorPersonality, greetingEditorLanguage, greetingEditorDaypart, companionSettings.companionNickname);
  useEffect(() => {
    setGreetingTitleDraft(greetingEditorTemplate.title);
    setGreetingSubtitleDraft(greetingEditorTemplate.subtitle);
  }, [greetingEditorTemplate.title, greetingEditorTemplate.subtitle]);
  const [draft, setDraft] = useState("");
  const chatFormRef = useRef<HTMLFormElement>(null);
  const pendingVoiceTranscriptRef = useRef<string | null>(null);
  const voiceConversationSessionActiveRef = useRef(false);
  const voiceConversationStartSequenceRef = useRef(0);
  const voiceConversationAutoTurnPendingRef = useRef(false);
  const voiceConversationAutoTurnInProgressRef = useRef(false);
  const [voiceConversationAutoState, setVoiceConversationAutoState] = useState<"idle" | "responding" | "speaking" | "resuming">("idle");
  const [messages, setMessages] = useState<Message[]>([]);
  const [copiedMessageId, setCopiedMessageId] = useState<number | null>(null);
  const [contextUsageNotice, setContextUsageNotice] = useState("");
  const [conversations, setConversations] = useState<ConversationSummary[]>([]);
  const [conversationOrganization, setConversationOrganization] = useState<ConversationOrganization>(() => loadConversationOrganization());
  const [showArchivedConversations, setShowArchivedConversations] = useState(false);
  const [conversationCompanions, setConversationCompanions] = useState<ConversationCompanionMap>(() => loadConversationCompanions());
  const [activeConversationId, setActiveConversationId] = useState<number | null>(null);
  const [conversationName, setConversationName] = useState("A fresh start");
  const [memoryEnabled, setMemoryEnabled] = useState(false);
  const [awarenessSettings, setAwarenessSettings] = useState<AwarenessSettings>(DEFAULT_AWARENESS_SETTINGS);
  const [awarenessBusy, setAwarenessBusy] = useState(false);
  const [awarenessNotice, setAwarenessNotice] = useState("");
  const [awarenessItems, setAwarenessItems] = useState<AwarenessItem[]>([]);
  const [awarenessSuggestions, setAwarenessSuggestions] = useState<AwarenessSuggestion[]>([]);
  const [awarenessSourceMessage, setAwarenessSourceMessage] = useState<StoredMessage | null>(null);
  const [awarenessSourceItemId, setAwarenessSourceItemId] = useState<number | null>(null);
  const [awarenessHistory, setAwarenessHistory] = useState<AwarenessHistoryEntry[]>([]);
  const [awarenessActivity, setAwarenessActivity] = useState<AwarenessActivityEntry[]>([]);
  const [awarenessSuppressions, setAwarenessSuppressions] = useState<AwarenessSuppression[]>([]);
  const [awarenessDraft, setAwarenessDraft] = useState("");
  const [awarenessCategory, setAwarenessCategory] = useState("interests");
  const [awarenessEditingId, setAwarenessEditingId] = useState<number | null>(null);
  const [awarenessEditDraft, setAwarenessEditDraft] = useState("");
  const [awarenessEditCategory, setAwarenessEditCategory] = useState("interests");
  const [memories, setMemories] = useState<SavedMemory[]>([]);
  const [memoryDraft, setMemoryDraft] = useState("");
  const [editingMemoryId, setEditingMemoryId] = useState<number | null>(null);
  const [editingMemoryDraft, setEditingMemoryDraft] = useState("");
  const [memoryBusy, setMemoryBusy] = useState(false);
  const [memoryNotice, setMemoryNotice] = useState("");
  const [memorySearchQuery, setMemorySearchQuery] = useState("");
  const [memorySearchResults, setMemorySearchResults] = useState<SavedMemory[] | null>(null);
  const [memorySearchTotal, setMemorySearchTotal] = useState(0);
  const [memorySearchOffset, setMemorySearchOffset] = useState(0);
  const [memorySearchBusy, setMemorySearchBusy] = useState(false);
  const [userProfile, setUserProfile] = useState<UserProfile>(DEFAULT_USER_PROFILE);
  const [userProfileDraft, setUserProfileDraft] = useState<UserProfile>(DEFAULT_USER_PROFILE);
  const [userProfileBusy, setUserProfileBusy] = useState(false);
  const [userProfileNotice, setUserProfileNotice] = useState("");
  const [appearanceTheme, setAppearanceTheme] = useState<ThemeId>("sunday-green");
  const [pendingThemeId, setPendingThemeId] = useState<ThemeId | null>(null);
  const [previousAppearanceTheme, setPreviousAppearanceTheme] = useState<ThemeId | null>(null);
  const [customThemes, setCustomThemes] = useState<CustomTheme[]>([]);
  const [customThemeName, setCustomThemeName] = useState("My custom theme");
  const [customThemeBase, setCustomThemeBase] = useState("#b42335");
  const [customThemeAccent, setCustomThemeAccent] = useState("#b42335");
  const [customThemeNeutral, setCustomThemeNeutral] = useState("#53645a");
  const [customThemeEditorMode, setCustomThemeEditorMode] = useState<"simple" | "advanced">("simple");
  const [customThemeEditingId, setCustomThemeEditingId] = useState<string | null>(null);
  const [customThemeNotice, setCustomThemeNotice] = useState("");

  const [appearanceMode, setAppearanceMode] = useState<AppearanceMode>("system");
  const [appearanceTextSize, setAppearanceTextSize] = useState<TextSize>("standard");
  const [interfaceDensity, setInterfaceDensity] = useState<InterfaceDensity>("comfortable");
  const [reduceMotion, setReduceMotion] = useState(false);
  const [appearancePreferencesLoaded, setAppearancePreferencesLoaded] = useState(false);
  const [systemPrefersLight, setSystemPrefersLight] = useState(false);
  const previewAppearanceMode: "light" | "dark" = appearanceMode === "system" ? (systemPrefersLight ? "light" : "dark") : appearanceMode;
  const previewThemeId = pendingThemeId ?? appearanceTheme;
  const previewThemeName = APPEARANCE_THEMES.find((theme) => theme.id === previewThemeId)?.name ?? customThemes.find((theme) => theme.id === previewThemeId)?.name ?? "Sunday Green";
  const previewThemeTokens = (() => {
    const builtIn = APPEARANCE_THEMES.find((theme) => theme.id === previewThemeId);
    if (builtIn) {
      if (previewAppearanceMode === "dark") return builtIn.preview;
      return { ...LIGHT_APPEARANCE_PREVIEWS[builtIn.id], "--green": builtIn.swatch, "--on-accent": getAccentTextColour(builtIn.swatch) };
    }
    const custom = customThemes.find((theme) => theme.id === previewThemeId);
    return custom ? buildCustomThemeTokens(custom, previewAppearanceMode) : APPEARANCE_THEMES[0].preview;
  })();
  const customThemeDraft: CustomTheme = {
    id: "custom-preview",
    name: customThemeName.trim() || "Your custom theme",
    base: normalizeHex(customThemeBase) ?? "#b42335",
    accent: normalizeHex(customThemeEditorMode === "simple" ? customThemeBase : customThemeAccent) ?? "#b42335",
    neutral: normalizeHex(customThemeEditorMode === "simple" ? "#53645a" : customThemeNeutral) ?? "#53645a",
  };
  const customThemeDraftTokens = buildCustomThemeTokens(customThemeDraft, previewAppearanceMode);
  const customThemeContrastChecks = auditCustomThemeContrast(customThemeDraftTokens);
  const customThemeContrastFailures = customThemeContrastChecks.filter((check) => !check.passes);
  const [launchAtLogin, setLaunchAtLogin] = useState(false);
  const [launchAtLoginBusy, setLaunchAtLoginBusy] = useState(false);
  const [launchAtLoginError, setLaunchAtLoginError] = useState("");
  const [runtimeStatus, setRuntimeStatus] = useState<RuntimeStatusSnapshot>({ status: "notInstalled", detail: null, startupMemory: null, session: null, usage: { completedGenerations: 0, cancelledGenerations: 0, failedGenerations: 0, totalGenerationDurationMs: 0, totalResponseBytes: 0, lastGenerationAtUnixSeconds: null } });
  const [runtimeBusy, setRuntimeBusy] = useState(false);
  const [runtimeError, setRuntimeError] = useState("");
  const [diagnosticsSnapshot, setDiagnosticsSnapshot] = useState<DiagnosticsSnapshot | null>(null);
  const [diagnosticsBusy, setDiagnosticsBusy] = useState(false);
  const diagnosticsRequestSequence = useRef(0);
  useEffect(() => () => { diagnosticsRequestSequence.current += 1; }, []);
  const [diagnosticsError, setDiagnosticsError] = useState("");
  const [diagnosticsExportBusy, setDiagnosticsExportBusy] = useState(false);
  const [diagnosticsExportReviewed, setDiagnosticsExportReviewed] = useState(false);
  const [diagnosticsExportStatus, setDiagnosticsExportStatus] = useState("");
  const [databaseBackupBusy, setDatabaseBackupBusy] = useState(false);
  const [databaseBackupStatus, setDatabaseBackupStatus] = useState("");
  const [databaseBackupError, setDatabaseBackupError] = useState("");
  const [databaseVerifyBusy, setDatabaseVerifyBusy] = useState(false);
  const [databaseVerifyStatus, setDatabaseVerifyStatus] = useState("");
  const [databaseVerifyError, setDatabaseVerifyError] = useState("");
  const [encryptedBackupPassword, setEncryptedBackupPassword] = useState("");
  const [encryptedBackupPasswordConfirm, setEncryptedBackupPasswordConfirm] = useState("");
  const [encryptedVerifyPassword, setEncryptedVerifyPassword] = useState("");
  const [encryptedBackupBusy, setEncryptedBackupBusy] = useState(false);
  const [encryptedBackupStatus, setEncryptedBackupStatus] = useState("");
  const [encryptedBackupError, setEncryptedBackupError] = useState("");
  const [encryptedVerifyBusy, setEncryptedVerifyBusy] = useState(false);
  const [encryptedVerifyStatus, setEncryptedVerifyStatus] = useState("");
  const [encryptedVerifyError, setEncryptedVerifyError] = useState("");
  const [localSetupReadiness, setLocalSetupReadiness] = useState<LocalSetupReadiness | null>(null);
  const [localSetupBusy, setLocalSetupBusy] = useState(false);
  const localSetupCheckSequence = useRef(0);
  const [runtimeProcessMemory, setRuntimeProcessMemory] = useState<RuntimeProcessMemorySnapshot | null>(null);
  const [runtimeMemoryBusy, setRuntimeMemoryBusy] = useState(false);
  const [runtimeMemoryCheckedAt, setRuntimeMemoryCheckedAt] = useState<number | null>(null);
  const [generationMemoryReport, setGenerationMemoryReport] = useState<RuntimeGenerationMemoryReport | null>(null);
  const [benchmarkBusy, setBenchmarkBusy] = useState(false);
  const [benchmarkProgress, setBenchmarkProgress] = useState<BenchmarkProgress | null>(null);
  const [benchmarkReport, setBenchmarkReport] = useState<BenchmarkRunReport | null>(null);
  const [benchmarkError, setBenchmarkError] = useState("");
  const [benchmarkHistory, setBenchmarkHistory] = useState<BenchmarkHistoryEntry[]>([]);
  const [benchmarkHistoryBusy, setBenchmarkHistoryBusy] = useState(false);
  const [benchmarkHistoryError, setBenchmarkHistoryError] = useState("");
  const [benchmarkHistoryStatus, setBenchmarkHistoryStatus] = useState("");
  const [benchmarkHistorySearch, setBenchmarkHistorySearch] = useState("");
  const [benchmarkHistoryStatusFilter, setBenchmarkHistoryStatusFilter] = useState<"all" | "completed" | "cancelled" | "failed">("all");
  const [benchmarkHistorySort, setBenchmarkHistorySort] = useState<BenchmarkHistorySort>("newest");
  const [benchmarkComparisonSelection, setBenchmarkComparisonSelection] = useState<Record<number, number>>({});
  const [hardwareSnapshot, setHardwareSnapshot] = useState<HardwareSnapshot | null>(null);
  const [hardwareBusy, setHardwareBusy] = useState(false);
  const [hardwareError, setHardwareError] = useState("");
  const [monitorRunning, setMonitorRunning] = useState(false);
  const [monitorPaused, setMonitorPaused] = useState(false);
  const [liveMetrics, setLiveMetrics] = useState<LiveSystemMetrics | null>(null);
  const [monitorError, setMonitorError] = useState("");
  const [monitorExportNotice, setMonitorExportNotice] = useState("");
  const [monitorHistory, setMonitorHistory] = useState<{ capturedAtUnixMillis: number; cpu: number | null; ram: number | null; systemUsedMemoryBytes: number | null; systemAvailableMemoryBytes: number | null; systemTotalMemoryBytes: number | null; battery: number | null; batteryState: string; cpuState: string; processMemoryState: string; gpuState: string; gpuAdapterCount: number | null; networkState: string; networkInterfaceCount: number | null; systemDiskState: string; systemDiskCount: number | null; processDiskIoState: string; processResidentBytes: number | null; processVirtualBytes: number | null; processRead: number | null; processWrite: number | null; download: number | null; upload: number | null; diskRead: number | null; diskWrite: number | null; gpu: Record<string, number | null>; gpuMemory: Record<string, number | null>; cores: (number | null)[]; coreCount: number; storageVolumeCount: number; storageVolumes: { totalBytes: number | null; usedBytes: number | null; availableBytes: number | null; usedPercent: number | null; status: string }[] }[]>([]);
  const [executablePath, setExecutablePath] = useState("");
  const [modelPath, setModelPath] = useState("");
  const [contextTokens, setContextTokens] = useState("2048");
  const [cpuThreads, setCpuThreads] = useState("");
  const [maxTokens, setMaxTokens] = useState("512");
  const [temperature, setTemperature] = useState("0.7");
  const [topP, setTopP] = useState("0.9");
  const [engineSettingsNotice, setEngineSettingsNotice] = useState("");
  const [localModels, setLocalModels] = useState<LocalModel[]>([]);
  const [modelDisplayName, setModelDisplayName] = useState("");
  const [modelSource, setModelSource] = useState("");
  const [modelLicense, setModelLicense] = useState("");
  const [modelCatalogBusy, setModelCatalogBusy] = useState(false);
  const [modelVerifications, setModelVerifications] = useState<Record<string, ModelVerification>>({});
  const [modelAuditBusy, setModelAuditBusy] = useState(false);
  const [modelAuditReport, setModelAuditReport] = useState<ModelAuditReport | null>(null);
  const [speechModelCatalog, setSpeechModelCatalog] = useState<SpeechModelCatalogSnapshot | null>(null);
  const [speechModelDownloadStatus, setSpeechModelDownloadStatus] = useState<SpeechModelDownloadStatus | null>(null);
  const [speechModelBusy, setSpeechModelBusy] = useState(false);
  const [speechModelNotice, setSpeechModelNotice] = useState("");
  const [speechModelVerifications, setSpeechModelVerifications] = useState<Record<string, SpeechModelVerification>>({});
  const [audioCaptureStatus, setAudioCaptureStatus] = useState<AudioCaptureStatus | null>(null);
  const [audioDevices, setAudioDevices] = useState<AudioInputDevice[]>([]);
  const [selectedAudioDeviceId, setSelectedAudioDeviceId] = useState<string>("");
  const [speechLanguage, setSpeechLanguage] = useState<"auto" | "en" | "ur">("auto");
  const [speechCaptureDuration, setSpeechCaptureDuration] = useState<number>(60);
  const [speechTranscript, setSpeechTranscript] = useState<SpeechTranscription | null>(null);
  const [speechTranscriptDraft, setSpeechTranscriptDraft] = useState("");
  const [speechCaptureBusy, setSpeechCaptureBusy] = useState(false);
  const [speechTranscriptionBusy, setSpeechTranscriptionBusy] = useState(false);
  const [speechCaptureNotice, setSpeechCaptureNotice] = useState("");
  const [awarenessCaptureStatus, setAwarenessCaptureStatus] = useState<AwarenessCaptureStatus | null>(null);
  const [awarenessCaptureBusy, setAwarenessCaptureBusy] = useState(false);
  const [awarenessShortcut, setAwarenessShortcut] = useState<AwarenessShortcutId>(() => loadAwarenessShortcutPreference());
  const [awarenessShortcutNotice, setAwarenessShortcutNotice] = useState("");
  const awarenessShortcutActionRef = useRef<() => void>(() => {});
  const [awarenessCaptureNotice, setAwarenessCaptureNotice] = useState("Awareness is stopped. Microphone capture is inactive.");
  const [voiceConversationStatus, setVoiceConversationStatus] = useState<VoiceConversationCaptureStatus | null>(null);
  const [voiceConversationTranscriptDraft, setVoiceConversationTranscriptDraft] = useState("");
  const [voiceConversationBusy, setVoiceConversationBusy] = useState(false);
  const [voiceConversationNotice, setVoiceConversationNotice] = useState("");
  const [speechOutputStatus, setSpeechOutputStatus] = useState<SpeechOutputStatus>({ status: "idle", detail: "Speech output is idle." });
  const [speechOutputVoices, setSpeechOutputVoices] = useState<SpeechOutputVoice[]>([]);
  const [speechOutputVoiceId, setSpeechOutputVoiceId] = useState(() => { try { return window.localStorage.getItem("midsunday-speech-output-voice-v1") ?? ""; } catch { return ""; } });
  const [speechOutputVoicesBusy, setSpeechOutputVoicesBusy] = useState(false);
  const [speechOutputVoicesNotice, setSpeechOutputVoicesNotice] = useState("Installed system voices have not been checked yet.");
  const [speechOutputBusy, setSpeechOutputBusy] = useState(false);
  const [speechOutputMessageId, setSpeechOutputMessageId] = useState<number | null>(null);
  const [verifyingModelId, setVerifyingModelId] = useState<string | null>(null);
  const [modelMetadata, setModelMetadata] = useState<Record<string, GgufMetadata>>({});
  const [inspectingModelId, setInspectingModelId] = useState<string | null>(null);
  const [modelKvCacheEstimates, setModelKvCacheEstimates] = useState<Record<string, KvCacheEstimate>>({});
  const [modelTensorAnalyses, setModelTensorAnalyses] = useState<Record<string, TensorStorageAnalysis>>({});
  const [modelMemoryEvidence, setModelMemoryEvidence] = useState<Record<string, ModelMemoryEvidence>>({});
  const [assessingMemoryModelId, setAssessingMemoryModelId] = useState<string | null>(null);
  const [analysingTensorModelId, setAnalysingTensorModelId] = useState<string | null>(null);
  const [estimatingKvCacheModelId, setEstimatingKvCacheModelId] = useState<string | null>(null);
  const [isGenerating, setIsGenerating] = useState(false);
  const [importBusy, setImportBusy] = useState(false);
  const importFileRef = useRef<HTMLInputElement>(null);
  const [memoryImportBusy, setMemoryImportBusy] = useState(false);
  const memoryImportFileRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    if (!monitorRunning || monitorPaused || section !== "settings") return;
    let active = true;
    let pollInFlight = false;
    const poll = () => {
      if (pollInFlight) return;
      pollInFlight = true;
      invoke<LiveSystemMetrics>("get_live_system_metrics")
        .then((snapshot) => {
          if (!active) return;
          setLiveMetrics(snapshot);
          setMonitorError("");
          const clampPercent = (value: number | null) => value === null || !Number.isFinite(value) ? null : Math.max(0, Math.min(100, value));
          const ram = snapshot.totalMemoryBytes > 0 ? clampPercent((snapshot.usedMemoryBytes / snapshot.totalMemoryBytes) * 100) : null;
          const finiteNonNegative = (value: number | null) => value !== null && Number.isFinite(value) && value >= 0 ? value : null;
          setMonitorHistory((previous) => [...previous, {
            capturedAtUnixMillis: snapshot.capturedAtUnixMillis,
            cpu: clampPercent(snapshot.cpuUsagePercent),
            ram,
            systemUsedMemoryBytes: finiteNonNegative(snapshot.usedMemoryBytes),
            systemAvailableMemoryBytes: finiteNonNegative(snapshot.availableMemoryBytes),
            systemTotalMemoryBytes: finiteNonNegative(snapshot.totalMemoryBytes),
            storageVolumeCount: snapshot.storageVolumes.length,
            storageVolumes: snapshot.storageVolumes
              .map((volume) => {
                const totalBytes = finiteNonNegative(volume.totalBytes);
                const availableRaw = finiteNonNegative(volume.availableBytes);
                const availableBytes = totalBytes !== null && availableRaw !== null ? Math.min(totalBytes, availableRaw) : null;
                const usedBytes = totalBytes !== null && availableBytes !== null ? totalBytes - availableBytes : null;
                const usedPercent = totalBytes !== null && totalBytes > 0 && usedBytes !== null ? clampPercent((usedBytes / totalBytes) * 100) : null;
                return { totalBytes, usedBytes, availableBytes, usedPercent, status: normalizeStorageState(volume.status) };
              })
              .sort((a, b) => (b.totalBytes ?? -1) - (a.totalBytes ?? -1))
              .slice(0, 16),
            battery: clampPercent(snapshot.battery.chargePercent),
            batteryState: normalizeBatteryState(snapshot.battery.state),
            cpuState: normalizeCpuState(snapshot.cpuStatus),
            processMemoryState: normalizeProcessMemoryState(snapshot.processMemory.status),
            gpuState: normalizeGpuState(snapshot.gpu.status),
            gpuAdapterCount: Number.isSafeInteger(snapshot.gpu.adapterCount) && snapshot.gpu.adapterCount >= 0 ? snapshot.gpu.adapterCount : null,
            networkState: normalizeNetworkState(snapshot.networkStatus),
            networkInterfaceCount: Number.isSafeInteger(snapshot.networkInterfaceCount) && snapshot.networkInterfaceCount >= 0 ? snapshot.networkInterfaceCount : null,
            systemDiskState: normalizeSystemDiskState(snapshot.systemDiskStatus),
            systemDiskCount: Number.isSafeInteger(snapshot.systemDiskCount) && snapshot.systemDiskCount >= 0 ? snapshot.systemDiskCount : null,
            processDiskIoState: normalizeProcessDiskIoState(snapshot.processDiskIoStatus),
            processResidentBytes: finiteNonNegative(snapshot.processMemory.residentBytes),
            processVirtualBytes: finiteNonNegative(snapshot.processMemory.virtualBytes),
            processRead: finiteNonNegative(snapshot.processReadBytesPerSecond),
            processWrite: finiteNonNegative(snapshot.processWriteBytesPerSecond),
            download: finiteNonNegative(snapshot.downloadBytesPerSecond),
            upload: finiteNonNegative(snapshot.uploadBytesPerSecond),
            diskRead: finiteNonNegative(snapshot.systemDiskReadBytesPerSecond),
            diskWrite: finiteNonNegative(snapshot.systemDiskWriteBytesPerSecond),
            gpu: Object.fromEntries(snapshot.gpu.adapters.map((adapter) => [adapter.label, clampPercent(adapter.utilizationPercent)])),
            gpuMemory: Object.fromEntries(snapshot.gpu.adapters.map((adapter) => [adapter.label, clampPercent(adapter.memoryUtilizationPercent)])), 
            cores: snapshot.cpuCoreUsagePercent.map((usage) => clampPercent(usage)),
            coreCount: snapshot.cpuCoreUsagePercent.length,
          }].slice(-36));
        })
        .catch(() => { if (active) setMonitorError("Live measurements are temporarily unavailable."); })
        .finally(() => { pollInFlight = false; });
    };
    poll();
    const timer = window.setInterval(poll, 1500);
    return () => { active = false; window.clearInterval(timer); };
  }, [monitorRunning, monitorPaused, section]);

  useEffect(() => {
    const media = window.matchMedia("(prefers-color-scheme: light)");
    const updateSystemAppearance = () => setSystemPrefersLight(media.matches);
    updateSystemAppearance();
    media.addEventListener("change", updateSystemAppearance);
    return () => media.removeEventListener("change", updateSystemAppearance);
  }, []);

  useEffect(() => {
    try {
      const savedCustomThemes = parseCustomThemes(window.localStorage.getItem(CUSTOM_THEME_STORAGE_KEY));
      setCustomThemes(savedCustomThemes);
      const saved = window.localStorage.getItem("midsunday-appearance-v1");
      if (saved) {
        const parsed = JSON.parse(saved) as { theme?: string; mode?: string; textSize?: string; density?: string; reduceMotion?: boolean };
        if (APPEARANCE_THEMES.some((theme) => theme.id === parsed.theme) || savedCustomThemes.some((theme) => theme.id === parsed.theme)) setAppearanceTheme(parsed.theme as ThemeId);
        if (["system", "light", "dark"].includes(parsed.mode ?? "")) setAppearanceMode(parsed.mode as AppearanceMode);
        if (["standard", "large", "largest"].includes(parsed.textSize ?? "")) setAppearanceTextSize(parsed.textSize as TextSize);
        if (["comfortable", "compact"].includes(parsed.density ?? "")) setInterfaceDensity(parsed.density as InterfaceDensity);
        if (typeof parsed.reduceMotion === "boolean") setReduceMotion(parsed.reduceMotion);
      }
    } catch {
      // Invalid or unavailable local preferences fall back to the built-in defaults.
    } finally {
      setAppearancePreferencesLoaded(true);
    }
  }, []);

  useEffect(() => {
    try {
      window.localStorage.setItem(VOICE_MODE_STORAGE_KEY, JSON.stringify(voicePreferences));
    } catch {
      // Voice preferences remain active for this session if local storage is unavailable.
    }
  }, [voicePreferences]);

  // Persist each independent mode in the native manager. The React preference
  // changes only after native acknowledgement, so a disabled mode cannot be
  // re-enabled by a stale UI state or shortcut.
  const updateNativeVoiceMode = useCallback(async (mode: "awareness" | "voiceConversation" | "pushToTalk", enabled: boolean) => {
    if (mode === "voiceConversation" && !enabled) await stopVoiceConversation();
    try {
      await invoke("set_voice_mode_enabled", { mode, enabled });
      const preferenceKey = mode === "awareness" ? "awarenessEnabled" : mode === "voiceConversation" ? "voiceConversationEnabled" : "pushToTalkEnabled";
      setVoicePreferences((current) => ({ ...current, [preferenceKey]: enabled }));
      setPrivacyGateNotice(mode === "awareness" ? "Awareness preference saved in the native privacy gate." : mode === "voiceConversation" ? "Voice Conversation preference saved in the native privacy gate." : "Push-to-Talk preference saved in the native privacy gate.");
      return true;
    } catch (error) {
      setPrivacyGateNotice("Could not update the native voice-mode permission: " + String(error));
      return false;
    }
  }, []);

  // Apply a privacy change through the native manager before unlocking the
  // controls again. A failed IPC leaves every voice-mode control locked and
  // exposes a retry action; the UI never assumes the change succeeded.
  const synchronizeNativePrivacyGate = useCallback(async (enabled: boolean, savePreference: boolean) => {
    if (!enabled) await stopVoiceConversation();
    setNativePrivacyGateReady(false);
    setPrivacyGateNotice(enabled
      ? "Enabling the microphone privacy gate…"
      : "Closing the native microphone privacy gate…");
    if (savePreference) {
      setVoicePreferences((current) => ({ ...current, microphonePrivacyEnabled: enabled }));
    }
    try {
      await invoke("set_microphone_privacy_enabled", { enabled });
      setNativePrivacyGateReady(true);
      setPrivacyGateNotice(enabled
        ? "Microphone privacy is enabled. Capture still requires a separate, explicit action."
        : "Microphone privacy is off. The native capture manager is locked.");
      return true;
    } catch (error) {
      setNativePrivacyGateReady(false);
      setPrivacyGateNotice("Could not synchronize microphone privacy: " + String(error) + ". Voice controls remain locked. Retry synchronization.");
      if (!savePreference && enabled) {
        setVoicePreferences((current) => ({ ...current, microphonePrivacyEnabled: false }));
      }
      return false;
    }
  }, []);

  // All native mode gates start closed on every launch. Restore each saved
  // preference first, then synchronize the master privacy gate last.
  useEffect(() => {
    let active = true;
    const synchronize = async () => {
      setNativePrivacyGateReady(false);
      setPrivacyGateNotice("Synchronizing voice-mode permissions with the local core…");
      try {
        await Promise.all([
          invoke("set_voice_mode_enabled", { mode: "awareness", enabled: voicePreferences.awarenessEnabled }),
          invoke("set_voice_mode_enabled", { mode: "voiceConversation", enabled: voicePreferences.voiceConversationEnabled }),
          invoke("set_voice_mode_enabled", { mode: "pushToTalk", enabled: voicePreferences.pushToTalkEnabled }),
        ]);
        await invoke("set_microphone_privacy_enabled", { enabled: voicePreferences.microphonePrivacyEnabled });
        if (!active) return;
        setNativePrivacyGateReady(true);
        setPrivacyGateNotice(voicePreferences.microphonePrivacyEnabled
          ? "Microphone privacy is enabled. Only individually enabled modes may request their own explicit capture action."
          : "Microphone privacy is off. The native capture manager is locked.");
      } catch (error) {
        if (!active) return;
        setNativePrivacyGateReady(false);
        setPrivacyGateNotice("Could not synchronize saved voice permissions: " + String(error) + ". Voice controls remain locked. Restart midSunday to retry.");
      }
    };
    void synchronize();
    return () => { active = false; };
  }, [voicePreferences.awarenessEnabled, voicePreferences.voiceConversationEnabled, voicePreferences.pushToTalkEnabled, voicePreferences.microphonePrivacyEnabled]);
  useEffect(() => {
    if (!appearancePreferencesLoaded) return;
    document.documentElement.dataset.theme = appearanceTheme;
    document.documentElement.dataset.mode = appearanceMode;
    const customTheme = customThemes.find((theme) => theme.id === appearanceTheme);
    if (customTheme) {
      const paletteMode = appearanceMode === "light" || (appearanceMode === "system" && window.matchMedia("(prefers-color-scheme: light)").matches) ? "light" : "dark";
      for (const [token, value] of Object.entries(buildCustomThemeTokens(customTheme, paletteMode))) {
        document.documentElement.style.setProperty(token, value);
      }
    } else {
      for (const token of CUSTOM_THEME_TOKEN_NAMES) document.documentElement.style.removeProperty(token);
    }
    document.documentElement.dataset.textSize = appearanceTextSize;
    document.documentElement.dataset.density = interfaceDensity;
    document.documentElement.dataset.reduceMotion = String(reduceMotion);
    try {
      window.localStorage.setItem("midsunday-appearance-v1", JSON.stringify({
        theme: appearanceTheme, mode: appearanceMode, textSize: appearanceTextSize,
        density: interfaceDensity, reduceMotion,
      }));
    } catch {
      // Appearance remains active for this session if local storage is unavailable.
    }
    if (customTheme && appearanceMode === "system") {
      const media = window.matchMedia("(prefers-color-scheme: light)");
      const refreshSystemPalette = () => {
        const nextMode = media.matches ? "light" : "dark";
        for (const [token, value] of Object.entries(buildCustomThemeTokens(customTheme, nextMode))) {
          document.documentElement.style.setProperty(token, value);
        }
      };
      media.addEventListener("change", refreshSystemPalette);
      return () => media.removeEventListener("change", refreshSystemPalette);
    }
  }, [appearancePreferencesLoaded, appearanceTheme, appearanceMode, appearanceTextSize, interfaceDensity, reduceMotion, customThemes]);

  useEffect(() => {
    if (!appearancePreferencesLoaded) return;
    try {
      window.localStorage.setItem(CUSTOM_THEME_STORAGE_KEY, JSON.stringify(customThemes));
    } catch {
      setCustomThemeNotice("Custom themes are active for this session but could not be saved in local app storage.");
    }
  }, [appearancePreferencesLoaded, customThemes]);

  useEffect(() => {
    let active = true;
    Promise.all([isAutostartEnabled(), invoke<boolean>("should_enable_default_autostart")])
      .then(async ([enabled, shouldEnableByDefault]) => {
        let resolved = enabled;
        if (shouldEnableByDefault && !enabled) {
          await enableAutostart();
          resolved = await isAutostartEnabled();
        }
        if (active) setLaunchAtLogin(resolved);
      })
      .catch(() => { if (active) setLaunchAtLoginError("Could not initialize or read the operating-system startup setting."); });
    invoke<string>("get_app_status")
      .then((message) => {
        if (!active) return;
        setBackendMessage(message);
        setBackendState("connected");
      })
      .catch(() => {
        if (!active) return;
        setBackendMessage("The local Rust core could not be reached.");
        setBackendState("error");
      });
    const refreshRuntimeStatus = () => {
      invoke<RuntimeStatusSnapshot>("get_runtime_status")
        .then((snapshot) => { if (active) setRuntimeStatus(snapshot); })
        .catch(() => { if (active) setRuntimeError("Could not read local engine status."); });
    };
    invoke<ConversationSummary[]>("list_conversations")
      .then(async (items) => {
        if (!active) return;
        setConversationHistoryLoaded(true);
        setHasConversationHistory(items.length > 0);
        if (items.length === 0) return;
        setConversations(items);
        const latest = items[0];
        const saved = await invoke<StoredMessage[]>("get_conversation_messages", { conversationId: latest.id });
        if (!active) return;
        setActiveConversationId(latest.id);
        setConversationName(latest.title);
        setMessages(saved.map((message) => ({ id: message.id, role: message.role, text: message.content })));
      })
      .catch(() => { if (active) setRuntimeError("Could not load local conversations."); });
    invoke<LocalModel[]>("list_local_models").then((items) => { if (active) setLocalModels(items); }).catch(() => { if (active) setRuntimeError("Could not load the local model library."); });
    invoke<SpeechModelCatalogSnapshot>("get_speech_model_catalog").then((snapshot) => { if (active) setSpeechModelCatalog(snapshot); }).catch((error) => { if (active) setSpeechModelNotice("Could not load the speech-model manager: " + String(error)); });
    invoke<SpeechModelDownloadStatus>("get_speech_model_download_status").then((status) => { if (active) setSpeechModelDownloadStatus(status); }).catch(() => { if (active) setSpeechModelNotice("Speech-model download status is unavailable."); });
    Promise.all([
      invoke<SavedMemory[]>("list_saved_memories"),
      invoke<boolean>("get_memory_enabled"),
      invoke<UserProfile>("get_user_profile"),
      invoke<AwarenessSettings>("get_awareness_settings"),
      invoke<AwarenessItem[]>("list_awareness_items"),
      invoke<AwarenessHistoryEntry[]>("list_awareness_history"),
      invoke<AwarenessActivityEntry[]>("list_awareness_activity"),
    ]).then(([items, enabled, profile, awareness, awarenessRecords, history, activity]) => {
      if (!active) return;
      setMemories(items);
      setMemoryEnabled(enabled);
      setUserProfile(profile);
      setUserProfileDraft(profile);
      setAwarenessSettings(awareness);
      setAwarenessItems(awarenessRecords);
      setAwarenessHistory(history);
      setAwarenessActivity(activity);
    }).catch(() => { if (active) setMemoryNotice("Could not load saved memory, Awareness, or profile settings."); });
    invoke<CompanionSettings>("get_companion_settings")
      .then(async (settings) => {
        if (!active) return;
        let resolvedSettings = settings;
        const savedMap = loadConversationCompanions();
        setConversationCompanions(savedMap);
        try {
          const savedChats = await invoke<ConversationSummary[]>("list_conversations");
          const latest = savedChats[0];
          const reconciledMap = reconcileConversationCompanionMap(
            savedMap,
            savedChats.map((conversation) => conversation.id),
            settings.profiles.map((profile) => profile.id)
          );
          const mapChanged = JSON.stringify(reconciledMap) !== JSON.stringify(savedMap);
          if (mapChanged) {
            const persisted = persistConversationCompanionMap(reconciledMap, saveConversationCompanions);
            if (persisted) setConversationCompanions(persisted);
            else if (active) setCompanionNotice("Saved conversation companion preferences could not be fully repaired in local storage. Existing preferences remain available for this session.");
          }
          const remembered = latest ? reconciledMap[String(latest.id)] : undefined;
          if (remembered) {
            if (remembered !== settings.selectedPersonality) {
              resolvedSettings = await invoke<CompanionSettings>("save_companion_settings", {
                value: { ...settings, selectedPersonality: remembered },
              });
            }
          }
        } catch {
          // The global companion setting remains available if per-chat restoration cannot be read.
        }
        if (!active) return;
        companionSettingsSavedRef.current = resolvedSettings;
        setCompanionSettings(resolvedSettings);
        setCompanionLoadSucceeded(true);
        const selectedProfile = settings.profiles.find((profile) => settings.selectedPersonality === "profile:" + profile.id);
        if (selectedProfile) {
          setProfileDraftName(selectedProfile.name);
          setProfileDraftInstructions(selectedProfile.instructions);
          setProfilePersonalityDraft(selectedProfile.personalityDraft ?? DEFAULT_CUSTOM_PERSONALITY_DRAFT);
          setProfileDraftIsLegacy(!selectedProfile.personalityDraft);
        }
        setCompanionLoaded(true);
      })
      .catch(() => { if (active) { setRuntimeError("Could not load saved companion settings."); setCompanionLoaded(true); } });
    invoke<EngineSettings>("get_engine_settings")
      .then((settings) => {
        if (!active) return;
        setExecutablePath(settings.executablePath);
        setModelPath(settings.modelPath);
        setContextTokens(String(settings.contextTokens));
        setCpuThreads(settings.cpuThreads === null ? "" : String(settings.cpuThreads));
        setMaxTokens(String(settings.maxTokens));
        setTemperature(String(settings.temperature));
        setTopP(String(settings.topP));
      })
      .catch(() => { if (active) setRuntimeError("Could not load saved local engine settings."); });
    invoke<HardwareSnapshot>("get_hardware_snapshot", { modelPath: modelPath.trim() || null })
      .then((snapshot) => { if (active) { setHardwareSnapshot(snapshot); setHardwareError(""); } })
      .catch((error) => { if (active) setHardwareError("Hardware information is unavailable: " + String(error)); });
    refreshRuntimeStatus();
    const statusTimer = window.setInterval(refreshRuntimeStatus, 1500);
    return () => { active = false; window.clearInterval(statusTimer); };
  }, []);

  async function persistCompanionSettings(next: CompanionSettings) {
    const result = await persistCompanionSettingsCandidate(
      next,
      companionSettingsSavedRef.current,
      (value) => invoke<CompanionSettings>("save_companion_settings", { value })
    );
    if (result.saved) {
      companionSettingsSavedRef.current = result.settings;
      setCompanionSettings(result.settings);
      setCompanionNotice("Companion settings saved on this device.");
      return true;
    }
    setCompanionSettings(result.settings);
    const selectedProfile = result.settings.profiles.find((profile) => result.settings.selectedPersonality === "profile:" + profile.id);
    setProfileDraftName(selectedProfile?.name ?? "");
    setProfileDraftInstructions(selectedProfile?.instructions ?? "");
    setProfilePersonalityDraft(selectedProfile?.personalityDraft ?? DEFAULT_CUSTOM_PERSONALITY_DRAFT);
    setProfileDraftIsLegacy(Boolean(selectedProfile && !selectedProfile.personalityDraft));
    setCompanionNotice("Could not save companion settings. Unsaved changes were discarded and the last saved settings were restored.");
    return false;
  }

  useEffect(() => {
    if (!companionLoadSucceeded || !conversationHistoryLoaded || companionSettings.firstLaunchGreetingShown) return;
    const shouldConsumeFirstLaunch = hasConversationHistory || (section === "chat" && messages.length === 0 && activeConversationId === null);
    if (!shouldConsumeFirstLaunch || firstLaunchGreetingClaimRef.current) return;
    firstLaunchGreetingClaimRef.current = true;
    void persistCompanionSettings({ ...companionSettings, firstLaunchGreetingShown: true }).then((saved) => {
      if (!saved) firstLaunchGreetingClaimRef.current = false;
    });
  }, [companionLoadSucceeded, conversationHistoryLoaded, hasConversationHistory, companionSettings, section, messages.length, activeConversationId]);

  async function selectPersonality(id: string) {
    if (!companionLoaded) return;
    if (id !== personality && personality.startsWith("profile:") && profileHasUnsavedChanges) {
      if (!window.confirm("This character has unsaved changes. Discard them and switch companions?")) return;
    }
    const profile = companionSettings.profiles.find((item) => id === "profile:" + item.id);
    const next = { ...companionSettings, selectedPersonality: id };
    const result = await persistConversationCompanionSelection({
      currentSettings: companionSettings,
      nextSettings: next,
      conversationId: activeConversationId,
      personalityId: id,
      companions: conversationCompanions,
      persistSettings: persistCompanionSettings,
      persistCompanions: saveConversationCompanions
    });
    if (result.status === "saved") {
      if (activeConversationId !== null) setConversationCompanions(result.companions);
      if (profile) {
        setProfileDraftName(profile.name);
        setProfileDraftInstructions(profile.instructions);
        setProfilePersonalityDraft(profile.personalityDraft ?? DEFAULT_CUSTOM_PERSONALITY_DRAFT);
        setProfileDraftIsLegacy(!profile.personalityDraft);
      }
    } else if (result.status === "mapping-failed") {
      setCompanionNotice("The chat's companion preference could not be saved. The previous selection was restored; please try again.");
    } else if (result.status === "rollback-failed") {
      setCompanionNotice("The chat preference could not be saved, and the previous global selection could not be restored. The selected personality remains active, but this chat may need its preference repaired.");
    }
  }

  async function saveGreetingTemplate() {
    const title = greetingTitleDraft.trim();
    const subtitle = greetingSubtitleDraft.trim();
    if (!title || !subtitle) { setCompanionNotice("A greeting needs both a title and a message."); return; }
    const template: CompanionGreetingTemplate = { personalityId: greetingEditorPersonality, language: greetingEditorLanguage, daypart: greetingEditorDaypart, title, subtitle };
    const greetingTemplates = (companionSettings.greetingTemplates ?? []).filter((item) =>
      !(item.personalityId === template.personalityId && item.language === template.language && item.daypart === template.daypart)
    ).concat(template);
    await persistCompanionSettings({ ...companionSettings, greetingTemplates });
  }
  async function resetGreetingTemplate() {
    const greetingTemplates = (companionSettings.greetingTemplates ?? []).filter((item) =>
      !(item.personalityId === greetingEditorPersonality && item.language === greetingEditorLanguage && item.daypart === greetingEditorDaypart)
    );
    await persistCompanionSettings({ ...companionSettings, greetingTemplates });
  }
  async function saveCompanionNickname() {
    await persistCompanionSettings({ ...companionSettings, companionNickname: companionSettings.companionNickname.trim() });
  }

  async function saveCustomPersonality() {
    await persistCompanionSettings({ ...companionSettings, customInstructions: customPersonality });
  }

  async function createCustomProfile() {
    const name = newProfileName.trim();
    const built = buildCustomPersonalityInstructions(newProfileDraft);
    if (!name) {
      setCompanionNotice("Add a character name before creating the profile.");
      return;
    }
    if ("error" in built) {
      setCompanionNotice(built.error);
      return;
    }
    const id = "profile-" + Date.now().toString(36) + "-" + Math.random().toString(36).slice(2, 8);
    const instructions = built.instructions;
    const profile = { id, name, instructions, personalityDraft: newProfileDraft };
    const selectedId = "profile:" + id;
    const next = { ...companionSettings, selectedPersonality: selectedId, profiles: [...companionSettings.profiles, profile] };
    const result = await persistConversationCompanionSelection({
      currentSettings: companionSettings,
      nextSettings: next,
      conversationId: activeConversationId,
      personalityId: selectedId,
      companions: conversationCompanions,
      persistSettings: persistCompanionSettings,
      persistCompanions: saveConversationCompanions
    });
    if (result.status === "saved") {
      if (activeConversationId !== null) setConversationCompanions(result.companions);
      setProfileDraftName(name);
      setProfileDraftInstructions(instructions);
      setProfilePersonalityDraft(newProfileDraft);
      setProfileDraftIsLegacy(false);
      setNewProfileName("");
      setNewProfileDraft(DEFAULT_CUSTOM_PERSONALITY_DRAFT);
    } else if (result.status === "mapping-failed") {
      setCompanionNotice("The new character could not be assigned to this chat. The previous settings were restored; please try creating it again.");
    } else if (result.status === "rollback-failed") {
      setCompanionNotice("The new character was saved, but its chat preference could not be saved and the previous settings could not be restored. Review the selected character before continuing.");
    }
  }

  function discardCustomProfileChanges() {
    if (!selectedCustomProfile) return;
    setProfileDraftName(selectedCustomProfile.name);
    setProfileDraftInstructions(selectedCustomProfile.instructions);
    setProfilePersonalityDraft(selectedCustomProfile.personalityDraft ?? DEFAULT_CUSTOM_PERSONALITY_DRAFT);
    setProfileDraftIsLegacy(!selectedCustomProfile.personalityDraft);
    setCompanionNotice("Unsaved character edits were discarded. The saved version is restored.");
  }

  function regenerateProfileInstructions() {
    const built = buildCustomPersonalityInstructions(profilePersonalityDraft);
    if ("error" in built) { setCompanionNotice(built.error); return; }
    setProfileDraftInstructions(built.instructions);
    setProfileDraftIsLegacy(false);
    setCompanionNotice("Generated instructions refreshed from the structured personality choices. Review them before saving.");
  }

  async function runCustomPersonalitySample(name: string, instructions: string) {
    const safeName = name.trim();
    const safeInstructions = instructions.trim();
    setProfileSampleTitle(safeName || "Character preview");
    setProfileSampleMessages([]);
    setProfileSampleError("");
    if (!safeName || !safeInstructions) {
      setProfileSampleError("Add a character name and personality instructions before generating a sample.");
      return;
    }
    if (runtimeStatus.status !== "ready") {
      setProfileSampleError("Start your selected local model in Settings before generating a sample. No cloud model will be used.");
      return;
    }
    if (benchmarkBusy || isGenerating || profileSampleBusy) {
      setProfileSampleError("Finish the current generation or benchmark before starting a personality sample.");
      return;
    }
    const effectiveReplyLanguage = resolveReplyLanguagePreference(
      companionSettings.replyLanguagePreference,
      companionSettings.regionPreference,
      navigator.language,
      Intl.DateTimeFormat().resolvedOptions().timeZone,
    );
    const systemPrompt = buildCompanionSystemPrompt(
      "profile", safeInstructions, safeName, "", userProfile.preferredName,
      userProfile.useName, "", companionSettings.companionNickname, effectiveReplyLanguage,
    );
    if (new TextEncoder().encode(systemPrompt).byteLength > MAX_SYSTEM_PROMPT_BYTES) {
      setProfileSampleError("These character instructions are too large for a sample. Shorten them and try again.");
      return;
    }

    const sampleTurns = [
      "Hi! What kinds of things can you help me with?",
      "I've had a stressful day. Could you help me think through it?",
    ];
    const history: Array<{ role: "user" | "assistant"; content: string }> = [];
    setProfileSampleBusy(true);
    try {
      for (let index = 0; index < sampleTurns.length; index += 1) {
        const prompt = sampleTurns[index];
        const userMessageId = Date.now() + index * 2;
        const assistantMessageId = userMessageId + 1;
        setProfileSampleMessages((current) => [
          ...current,
          { id: userMessageId, role: "user", content: prompt },
          { id: assistantMessageId, role: "assistant", content: "" },
        ]);
        let responseText = "";
        const channel = new Channel<string>();
        channel.onmessage = (delta) => {
          responseText += delta;
          setProfileSampleMessages((current) => current.map((message) =>
            message.id === assistantMessageId ? { ...message, content: message.content + delta } : message
          ));
        };
        await invoke<RuntimeGenerationMemoryReport>("generate_local_response", {
          systemPrompt,
          prompt,
          history,
          maxTokens: Math.min(192, Math.max(16, Number(maxTokens) || 192)),
          temperature: Number(temperature),
          topP: Number(topP),
          onDelta: channel,
        });
        if (!responseText.trim()) throw new Error("The local model returned an empty sample reply.");
        history.push({ role: "user", content: prompt }, { role: "assistant", content: responseText });
      }
    } catch (error) {
      const detail = String(error);
      setProfileSampleError(detail.toLowerCase().includes("cancel")
        ? "Sample generation was stopped."
        : "Could not complete the local sample: " + detail);
    } finally {
      setProfileSampleBusy(false);
    }
  }

  async function previewNewCustomProfile() {
    const built = buildCustomPersonalityInstructions(newProfileDraft);
    if ("error" in built) {
      setProfileSampleTitle(newProfileName.trim() || "New character");
      setProfileSampleMessages([]);
      setProfileSampleError(built.error);
      return;
    }
    await runCustomPersonalitySample(newProfileName, built.instructions);
  }

  async function updateCustomProfile() {
    const id = personality.startsWith("profile:") ? personality.slice(8) : "";
    if (!id) return;
    const profiles = companionSettings.profiles.map((profile) => profile.id === id
      ? { ...profile, name: profileDraftName.trim(), instructions: profileDraftInstructions.trim(), personalityDraft: profilePersonalityDraft }
      : profile);
    await persistCompanionSettings({ ...companionSettings, profiles });
  }

  async function deleteCustomProfile() {
    const id = personality.startsWith("profile:") ? personality.slice(8) : "";
    if (!id) return;
    const profiles = companionSettings.profiles.filter((profile) => profile.id !== id);
    const greetingTemplates = (companionSettings.greetingTemplates ?? []).filter((template) => template.personalityId !== "profile:" + id);
    const nextCompanions = reassignDeletedConversationCompanion(conversationCompanions, "profile:" + id);
    if (!await persistCompanionSettings({ ...companionSettings, profiles, greetingTemplates, selectedPersonality: "best-friend" })) return;
    const persistedCompanions = persistConversationCompanionMap(nextCompanions, saveConversationCompanions);
    if (persistedCompanions) setConversationCompanions(persistedCompanions);
    else setCompanionNotice("The character was removed, but some conversation preferences could not be updated on this device. Those conversations will safely fall back to Best Friend when reopened.");
    setProfileDraftName("");
    setProfileDraftInstructions("");
    setProfilePersonalityDraft(DEFAULT_CUSTOM_PERSONALITY_DRAFT);
    setProfileDraftIsLegacy(false);
  }

  async function refreshMemories() {
    const items = await invoke<SavedMemory[]>("list_saved_memories");
    setMemories(items);
    setMemorySearchResults(null);
    setMemorySearchTotal(0);
    setMemorySearchOffset(0);
    return items;
  }

  async function searchSavedMemories(offset = 0) {
    if (memorySearchBusy) return;
    setMemorySearchBusy(true);
    setMemoryNotice("");
    try {
      const page = await invoke<{ items: SavedMemory[]; total: number; offset: number; limit: number }>(
        "search_saved_memories", { query: memorySearchQuery, offset }
      );
      setMemorySearchResults(page.items);
      setMemorySearchTotal(page.total);
      setMemorySearchOffset(page.offset);
    } catch (error) {
      setMemorySearchResults(null);
      setMemoryNotice("Could not search saved memories: " + String(error));
    } finally {
      setMemorySearchBusy(false);
    }
  }

  function clearMemorySearch() {
    setMemorySearchQuery("");
    setMemorySearchResults(null);
    setMemorySearchTotal(0);
    setMemorySearchOffset(0);
  }

  async function addMemory() {
    const content = memoryDraft.trim();
    if (!content || memoryBusy) return;
    setMemoryBusy(true);
    try {
      await invoke<SavedMemory>("create_saved_memory", { content });
      await refreshMemories();
      setMemoryDraft("");
      setMemoryNotice("Memory saved on this device. It will be used only while Local memory is enabled.");
    } catch (error) {
      setMemoryNotice("Could not save memory: " + String(error));
    } finally {
      setMemoryBusy(false);
    }
  }

  async function saveMemoryEdit() {
    if (editingMemoryId === null || memoryBusy) return;
    setMemoryBusy(true);
    try {
      await invoke<void>("update_saved_memory", { id: editingMemoryId, content: editingMemoryDraft });
      await refreshMemories();
      setEditingMemoryId(null);
      setEditingMemoryDraft("");
      setMemoryNotice("Memory updated.");
    } catch (error) {
      setMemoryNotice("Could not update memory: " + String(error));
    } finally {
      setMemoryBusy(false);
    }
  }

  async function deleteMemory(memory: SavedMemory) {
    if (memoryBusy || !window.confirm("Delete this saved memory from this device?")) return;
    setMemoryBusy(true);
    try {
      await invoke<void>("delete_saved_memory", { id: memory.id });
      await refreshMemories();
      if (editingMemoryId === memory.id) setEditingMemoryId(null);
      setMemoryNotice("Memory deleted from this device.");
    } catch (error) {
      setMemoryNotice("Could not delete memory: " + String(error));
    } finally {
      setMemoryBusy(false);
    }
  }

  async function clearSavedMemories() {
    if (memoryBusy || memories.length === 0) return;
    if (!window.confirm("Permanently delete every saved memory from this device? This does not delete conversation history.")) return;
    setMemoryBusy(true);
    try {
      await invoke<number>("clear_saved_memories");
      setMemories([]);
      setEditingMemoryId(null);
      setMemoryNotice("All saved memories deleted.");
    } catch (error) {
      setMemoryNotice("Could not clear saved memories: " + String(error));
    } finally {
      setMemoryBusy(false);
    }
  }

  async function saveUserProfile() {
    if (userProfileBusy) return;
    setUserProfileBusy(true);
    try {
      const saved = await invoke<UserProfile>("save_user_profile", { profile: userProfileDraft });
      setUserProfile(saved);
      setUserProfileDraft(saved);
      setUserProfileNotice("Your preferred name settings are saved on this device.");
    } catch (error) {
      setUserProfileNotice("Could not save your profile: " + String(error));
    } finally {
      setUserProfileBusy(false);
    }
  }

  async function saveAwarenessSettings(next: AwarenessSettings) {
    if (awarenessBusy) return;
    setAwarenessBusy(true);
    try {
      const saved = await invoke<AwarenessSettings>("save_awareness_settings", { settings: next });
      setAwarenessSettings(saved);
      setAwarenessNotice("Awareness preferences saved on this device.");
    } catch (error) {
      setAwarenessNotice("Could not save Awareness preferences: " + String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function toggleAwarenessSetting(key: "enabled" | "learnConversations" | "learnSearches" | "useInChat") {
    await saveAwarenessSettings({ ...awarenessSettings, [key]: !awarenessSettings[key] });
  }

  async function toggleAwarenessCategoryExclusion(category: string) {
    const excluded = awarenessSettings.excludedCategories.includes(category);
    const excludedCategories = excluded
      ? awarenessSettings.excludedCategories.filter((item) => item !== category)
      : [...awarenessSettings.excludedCategories, category];
    await saveAwarenessSettings({ ...awarenessSettings, excludedCategories });
  }

  async function refreshAwarenessItems() {
    const [items, history, suppressions, suggestions, activity] = await Promise.all([
      invoke<AwarenessItem[]>("list_awareness_items"),
      invoke<AwarenessHistoryEntry[]>("list_awareness_history"),
      invoke<AwarenessSuppression[]>("list_awareness_suppressions"),
      invoke<AwarenessSuggestion[]>("list_awareness_suggestions"),
      invoke<AwarenessActivityEntry[]>("list_awareness_activity"),
    ]);
    setAwarenessItems(items);
    setAwarenessHistory(history);
    setAwarenessSuppressions(suppressions);
    setAwarenessSuggestions(suggestions);
    setAwarenessActivity(activity);
  }

  async function analyzeCurrentConversation() {
    if (awarenessBusy || activeConversationId === null || isGenerating) return;
    if (!window.confirm("Analyse the currently open conversation with the active local model? The conversation stays on this device. Only screened suggestions will be added to Learning Review; nothing becomes permanent unless you approve it.")) return;
    setAwarenessBusy(true);
    setAwarenessNotice("");
    try {
      const created = await invoke<number>("analyze_conversation_for_awareness", { conversationId: activeConversationId });
      await refreshAwarenessItems();
      setAwarenessNotice(created > 0 ? created + " new suggestion" + (created === 1 ? "" : "s") + " added to Learning Review. Review each before approval." : "Analysis finished. No new safe suggestions were found (or matching suggestions already exist).");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function openAwarenessSourceMessage(messageId: number, itemId: number | null) {
    if (awarenessBusy || !Number.isSafeInteger(messageId) || messageId <= 0) return;
    setAwarenessBusy(true);
    setAwarenessNotice("");
    try {
      const message = await invoke<StoredMessage>("get_awareness_source_message", { messageId });
      setAwarenessSourceMessage(message);
      setAwarenessSourceItemId(itemId);
    } catch (error) {
      setAwarenessNotice("Could not open source evidence: " + String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function viewAwarenessSource(suggestion: AwarenessSuggestion) {
    if (suggestion.sourceType !== "conversation" || suggestion.sourceRecordId === null) return;
    await openAwarenessSourceMessage(suggestion.sourceRecordId, null);
  }

  async function viewSavedAwarenessSource(item: AwarenessItem) {
    if (item.sourceType !== "conversation" || item.sourceRecordId === null) return;
    await openAwarenessSourceMessage(item.sourceRecordId, item.id);
  }

  async function viewAwarenessActivitySource(entry: AwarenessActivityEntry) {
    if (entry.sourceType !== "conversation" || entry.sourceRecordId === null) return;
    await openAwarenessSourceMessage(entry.sourceRecordId, entry.awarenessItemId);
  }

  async function deleteAwarenessItemFromSourceEvidence() {
    if (awarenessBusy || awarenessSourceItemId === null || awarenessSourceMessage === null) return;
    if (!window.confirm("Delete this saved Awareness fact and block matching information from future automatic learning? The original conversation message will remain unchanged. Only a one-way fingerprint and metadata will be retained.")) return;
    setAwarenessBusy(true);
    try {
      await invoke<void>("delete_awareness_item_for_source", {
        id: awarenessSourceItemId,
        sourceMessageId: awarenessSourceMessage.id,
      });
      await refreshAwarenessItems();
      setAwarenessSourceMessage(null);
      setAwarenessSourceItemId(null);
      setAwarenessNotice("Saved fact deleted from this source review. Matching automatic relearning is blocked; your conversation remains unchanged.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function approveAwarenessSuggestion(suggestion: AwarenessSuggestion) {
    if (awarenessBusy) return;
    setAwarenessBusy(true);
    try {
      await invoke<AwarenessItem>("approve_awareness_suggestion", { id: suggestion.id });
      await refreshAwarenessItems();
      setAwarenessNotice("Suggestion approved and added to your local Awareness items.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function rejectAwarenessSuggestion(suggestion: AwarenessSuggestion) {
    if (awarenessBusy || !window.confirm("Reject this suggestion and block matching information from future automatic learning?")) return;
    setAwarenessBusy(true);
    try {
      await invoke<void>("reject_awareness_suggestion", { id: suggestion.id });
      await refreshAwarenessItems();
      setAwarenessNotice("Suggestion rejected. Matching information is now excluded from future automatic learning.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function clearAwarenessActivity() {
    if (awarenessBusy || awarenessActivity.length === 0) return;
    if (!window.confirm("Clear the learning activity log? This will not delete suggestions, Awareness items, or conversations.")) return;
    setAwarenessBusy(true);
    try {
      await invoke<number>("clear_awareness_activity");
      setAwarenessActivity([]);
      setAwarenessNotice("Learning activity log cleared. Your suggestions, Awareness items, and conversations remain.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function clearAwarenessHistory() {
    if (awarenessBusy || awarenessHistory.length === 0) return;
    if (!window.confirm("Clear the Awareness activity history? This will not delete your Awareness items.")) return;
    setAwarenessBusy(true);
    try {
      await invoke<number>("clear_awareness_history");
      setAwarenessHistory([]);
      setAwarenessNotice("Awareness activity history cleared. Your saved Awareness items remain.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function clearAwarenessSuppressions() {
    if (awarenessBusy || awarenessSuppressions.length === 0) return;
    if (!window.confirm("Clear all relearning exclusions? Matching information may become eligible for future automatic learning if you enable it later.")) return;
    setAwarenessBusy(true);
    try {
      await invoke<number>("clear_awareness_suppressions");
      setAwarenessSuppressions([]);
      setAwarenessNotice("Relearning exclusions cleared. This does not restore deleted Awareness items.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function addAwarenessItem() {
    if (!awarenessDraft.trim() || awarenessBusy) return;
    setAwarenessBusy(true);
    try {
      await invoke<AwarenessItem>("create_awareness_item", { content: awarenessDraft, category: awarenessCategory });
      await refreshAwarenessItems();
      setAwarenessDraft("");
      setAwarenessNotice("Awareness item saved locally. No activity was collected automatically.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function saveAwarenessEdit() {
    if (awarenessEditingId === null || awarenessBusy) return;
    setAwarenessBusy(true);
    try {
      await invoke<void>("update_awareness_item", { id: awarenessEditingId, content: awarenessEditDraft, category: awarenessEditCategory });
      await refreshAwarenessItems();
      setAwarenessEditingId(null);
      setAwarenessNotice("Awareness item updated on this device.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function deleteAwarenessItem(item: AwarenessItem) {
    if (awarenessBusy || !window.confirm("Delete this Awareness item and block matching information from future automatic learning? Only a fingerprint and source metadata will remain in the exclusion list.")) return;
    setAwarenessBusy(true);
    try {
      await invoke<void>("delete_awareness_item", { id: item.id });
      await refreshAwarenessItems();
      if (awarenessEditingId === item.id) setAwarenessEditingId(null);
      setAwarenessNotice("Awareness item deleted. A content fingerprint now blocks matching automatic relearning.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function clearAwarenessItems() {
    if (awarenessBusy || awarenessItems.length === 0) return;
    if (!window.confirm("Delete every Awareness item and block matching information from future automatic learning? Saved memories and conversations will remain untouched.")) return;
    setAwarenessBusy(true);
    try {
      await invoke<number>("clear_awareness_items");
      setAwarenessItems([]);
      setAwarenessEditingId(null);
      setAwarenessNotice("All Awareness items deleted. Matching content fingerprints remain blocked from automatic relearning.");
    } catch (error) {
      setAwarenessNotice(String(error));
    } finally {
      setAwarenessBusy(false);
    }
  }

  async function exportAwarenessItems() {
    try {
      const json = await invoke<string>("export_awareness_items");
      const blob = new Blob([json], { type: "application/json;charset=utf-8" });
      const url = URL.createObjectURL(blob);
      const anchor = document.createElement("a");
      anchor.href = url;
      anchor.download = `midsunday-awareness-${new Date().toISOString().slice(0, 10)}.json`;
      document.body.appendChild(anchor);
      anchor.click();
      anchor.remove();
      URL.revokeObjectURL(url);
      setAwarenessNotice("Awareness backup exported.");
    } catch (error) {
      setAwarenessNotice("Could not export Awareness: " + String(error));
    }
  }

  async function toggleMemoryEnabled() {
    const next = !memoryEnabled;
    try {
      const saved = await invoke<boolean>("set_memory_enabled", { enabled: next });
      setMemoryEnabled(saved);
      setMemoryNotice(saved ? "Local memory is enabled. Saved facts may be included in local model context." : "Local memory is disabled. Saved facts remain stored but are not sent to the local model.");
    } catch (error) {
      setMemoryNotice("Could not update memory setting: " + String(error));
    }
  }

  async function exportSavedMemories() {
    try {
      const json = await invoke<string>("export_saved_memories");
      const blob = new Blob([json], { type: "application/json;charset=utf-8" });
      const url = URL.createObjectURL(blob);
      const anchor = document.createElement("a");
      anchor.href = url;
      anchor.download = `midsunday-memories-${new Date().toISOString().slice(0, 10)}.json`;
      document.body.appendChild(anchor);
      anchor.click();
      anchor.remove();
      URL.revokeObjectURL(url);
      setMemoryNotice("Memory export saved. This JSON file is not password-encrypted.");
    } catch (error) {
      setMemoryNotice("Could not export memories: " + String(error));
    }
  }

  async function importSavedMemories(event: ChangeEvent<HTMLInputElement>) {
    const file = event.target.files?.[0];
    event.target.value = "";
    if (!file || memoryImportBusy) return;
    if (file.size > 20 * 1024 * 1024) {
      setMemoryNotice("That memory file is larger than the 20 MB import limit.");
      return;
    }
    if (!window.confirm("Import these saved memories into this device? Existing memories will never be overwritten. Exact duplicates will be skipped. This JSON import is not encrypted; only open files you trust.")) return;
    setMemoryImportBusy(true);
    setMemoryNotice("");
    try {
      const json = await file.text();
      const result = await invoke<{ imported: number; skippedDuplicates: number }>("import_saved_memories", { json });
      setMemories(await invoke<SavedMemory[]>("list_saved_memories"));
      setEditingMemoryId(null);
      setMemoryNotice(`Import complete: ${result.imported} added, ${result.skippedDuplicates} exact duplicates skipped. Existing memories were not overwritten.`);
    } catch (error) {
      setMemoryNotice("Could not import memories: " + String(error));
    } finally {
      setMemoryImportBusy(false);
    }
  }

  function buildMemoryContext(items: SavedMemory[]) {
    const selected: string[] = [];
    let bytes = 0;
    const encoder = new TextEncoder();
    for (const item of [...items].sort((a, b) => b.updatedAt - a.updatedAt)) {
      const line = "- " + item.content.trim();
      const size = encoder.encode(line).byteLength + 1;
      if (bytes + size > 4_096) continue;
      selected.push(line);
      bytes += size;
      if (selected.length >= 20) break;
    }
    return selected.reverse().join("\n");
  }


  function updateConversationOrganization(next: ConversationOrganization) {
    if (!saveConversationOrganization(next)) {
      setRuntimeError("Conversation organization could not be saved in local app storage. Check disk space and app permissions.");
      return;
    }
    setConversationOrganization(next);
  }

  function toggleConversationPinned(conversationId: number) {
    const pinned = conversationOrganization.pinned.includes(conversationId)
      ? conversationOrganization.pinned.filter((id) => id !== conversationId)
      : [...conversationOrganization.pinned, conversationId];
    updateConversationOrganization({ ...conversationOrganization, pinned });
  }

  function toggleConversationArchived(conversationId: number) {
    const archived = conversationOrganization.archived.includes(conversationId)
      ? conversationOrganization.archived.filter((id) => id !== conversationId)
      : [...conversationOrganization.archived, conversationId];
    updateConversationOrganization({ ...conversationOrganization, archived });
  }

  function rememberConversationCompanion(conversationId: number, personalityId: string) {
    const next = setConversationCompanion(conversationCompanions, conversationId, personalityId);
    const persisted = persistConversationCompanionMap(next, saveConversationCompanions);
    if (!persisted) {
      setCompanionNotice("The conversation's companion could not be saved in local app storage. Check available disk space and app permissions.");
      return false;
    }
    setConversationCompanions(persisted);
    return true;
  }


  async function refreshSpeechOutputVoices() {
    setSpeechOutputVoicesBusy(true);
    try {
      const voices = await invoke<SpeechOutputVoice[]>("list_speech_output_voices");
      setSpeechOutputVoices(voices);
      if (speechOutputVoiceId && !voices.some((voice) => voice.id === speechOutputVoiceId)) {
        setSpeechOutputVoiceId("");
        try { window.localStorage.removeItem("midsunday-speech-output-voice-v1"); } catch { /* Local preference storage may be unavailable. */ }
        setSpeechOutputVoicesNotice("The previously selected voice is no longer installed. System default has been selected.");
      } else {
        setSpeechOutputVoicesNotice(voices.length ? `Found ${voices.length} installed system voice${voices.length === 1 ? "" : "s"}.` : "No selectable system voices were reported. The operating-system default may still be available.");
      }
    } catch (error) {
      setSpeechOutputVoicesNotice("Could not list installed system voices: " + String(error));
    } finally { setSpeechOutputVoicesBusy(false); }
  }

  function beginCustomThemeEdit(theme: CustomTheme) {
    setCustomThemeEditingId(theme.id);
    setCustomThemeName(theme.name);
    setCustomThemeBase(theme.base);
    setCustomThemeAccent(theme.accent);
    setCustomThemeNeutral(theme.neutral);
    setCustomThemeNotice("Editing a local copy of " + theme.name + ".");
  }

  function resetCustomThemeDraft() {
    setCustomThemeEditingId(null);
    setCustomThemeName("My custom theme");
    setCustomThemeBase("#b42335");
    setCustomThemeAccent("#b42335");
    setCustomThemeNeutral("#53645a");
    setCustomThemeNotice("");
  }

  function applyPendingTheme() {
    if (!pendingThemeId) return;
    if (pendingThemeId !== appearanceTheme) setPreviousAppearanceTheme(appearanceTheme);
    setAppearanceTheme(pendingThemeId);
    setPendingThemeId(null);
    const name = APPEARANCE_THEMES.find((theme) => theme.id === pendingThemeId)?.name ?? customThemes.find((theme) => theme.id === pendingThemeId)?.name ?? "Theme";
    setCustomThemeNotice(name + " applied on this device.");
  }

  function cancelThemePreview() {
    setPendingThemeId(null);
    setCustomThemeNotice("Theme preview cancelled. Your current appearance is unchanged.");
  }

  function revertLastTheme() {
    if (!previousAppearanceTheme) return;
    const previous = previousAppearanceTheme;
    setAppearanceTheme(previous);
    setPendingThemeId(null);
    setPreviousAppearanceTheme(null);
    const name = APPEARANCE_THEMES.find((theme) => theme.id === previous)?.name ?? customThemes.find((theme) => theme.id === previous)?.name ?? "previous theme";
    setCustomThemeNotice("Reverted to " + name + ".");
  }

  function saveCustomTheme() {
    const accent = customThemeEditorMode === "simple" ? customThemeBase : customThemeAccent;
    const neutral = customThemeEditorMode === "simple" ? "#53645a" : customThemeNeutral;
    const validation = validateCustomTheme(customThemeName, customThemeBase, accent, neutral, customThemes, customThemeEditingId);
    if (validation) {
      setCustomThemeNotice(validation);
      return;
    }
    if (!hasAccessibleAccentText(accent)) {
      setCustomThemeNotice("This accent does not provide enough contrast with black or white text. Choose a darker or lighter accent before saving.");
      return;
    }
    const theme: CustomTheme = {
      id: customThemeEditingId ?? "custom-" + Date.now().toString(36),
      name: customThemeName.trim(),
      base: normalizeHex(customThemeBase)!,
      accent: normalizeHex(accent)!,
      neutral: normalizeHex(neutral)!,
    };
    setCustomThemes((current) => current.some((item) => item.id === theme.id)
      ? current.map((item) => item.id === theme.id ? theme : item)
      : [...current, theme]);
    setPendingThemeId(theme.id);
    setCustomThemeEditingId(theme.id);
    setCustomThemeNotice(theme.name + " saved. Review the preview, then apply it when you are ready.");
  }

  function exportSavedCustomThemes() {
    if (customThemes.length === 0) { setCustomThemeNotice("Save a custom theme before exporting."); return; }
    const blob = new Blob([exportCustomThemes(customThemes)], { type: "application/json" });
    const url = URL.createObjectURL(blob);
    const anchor = document.createElement("a");
    anchor.href = url; anchor.download = "midsunday-themes.json"; anchor.click();
    URL.revokeObjectURL(url);
    setCustomThemeNotice(customThemes.length + " custom theme" + (customThemes.length === 1 ? "" : "s") + " exported. The file contains palette values only.");
  }
  async function importCustomThemeFile(event: React.ChangeEvent<HTMLInputElement>) {
    const file = event.currentTarget.files?.[0];
    event.currentTarget.value = "";
    if (!file) return;
    if (file.size > 65536) { setCustomThemeNotice("Theme file is too large (maximum 64 KB)."); return; }
    try {
      const parsed = parseCustomThemeImport(await file.text());
      if (parsed.error) { setCustomThemeNotice(parsed.error); return; }
      const merged = mergeImportedCustomThemes(customThemes, parsed.themes);
      if (merged.imported === 0) { setCustomThemeNotice("No themes imported. Names may already exist or the 12-theme limit may be reached."); return; }
      setCustomThemes(merged.themes);
      setCustomThemeNotice(merged.imported + " theme" + (merged.imported === 1 ? "" : "s") + " imported" + (merged.skipped ? "; " + merged.skipped + " skipped because of duplicate names or the 12-theme limit." : "."));
    } catch { setCustomThemeNotice("The selected theme file could not be read."); }
  }

  function duplicateCustomTheme(theme: CustomTheme) {
    setCustomThemeEditingId(null);
    setCustomThemeName(theme.name + " Copy".slice(0, Math.max(0, 32 - theme.name.length)));
    setCustomThemeBase(theme.base);
    setCustomThemeAccent(theme.accent);
    setCustomThemeNeutral(theme.neutral);
    setCustomThemeEditorMode("advanced");
    setCustomThemeNotice("A copy is ready to edit. Save it to add it to your themes.");
  }

  function deleteCustomTheme(theme: CustomTheme) {
    setCustomThemes((current) => current.filter((item) => item.id !== theme.id));
    if (appearanceTheme === theme.id) { setAppearanceTheme("sunday-green"); setPreviousAppearanceTheme(null); }
    if (pendingThemeId === theme.id) setPendingThemeId(null);
    if (customThemeEditingId === theme.id) resetCustomThemeDraft();
    setCustomThemeNotice(theme.name + " was deleted from this device.");
  }

  function chooseSpeechOutputVoice(voiceId: string) {
    setSpeechOutputVoiceId(voiceId);
    try {
      if (voiceId) window.localStorage.setItem("midsunday-speech-output-voice-v1", voiceId);
      else window.localStorage.removeItem("midsunday-speech-output-voice-v1");
      setSpeechOutputVoicesNotice("Spoken-reply voice preference saved on this device.");
    } catch {
      setSpeechOutputVoicesNotice("The voice preference could not be saved in local app storage.");
    }
  }

  useEffect(() => { void refreshSpeechOutputVoices(); }, []);

  async function speakMessage(message: Message) {
    if (message.role !== "assistant" || !message.text.trim() || speechOutputBusy) return;
    setSpeechOutputBusy(true);
    setSpeechOutputMessageId(message.id);
    try {
      const status = await invoke<SpeechOutputStatus>("start_speech_output", { text: message.text, voiceId: speechOutputVoiceId || null });
      setSpeechOutputStatus(status);
      if (status.status !== "speaking") setSpeechOutputMessageId(null);
    } catch (error) {
      setSpeechOutputStatus({ status: "failed", detail: String(error) });
      setSpeechOutputMessageId(null);
    } finally { setSpeechOutputBusy(false); }
  }

  async function stopSpeechOutput() {
    setSpeechOutputBusy(true);
    try {
      setSpeechOutputStatus(await invoke<SpeechOutputStatus>("stop_speech_output"));
      setSpeechOutputMessageId(null);
    } catch (error) {
      setSpeechOutputStatus({ status: "failed", detail: "Could not stop speech playback: " + String(error) });
    } finally { setSpeechOutputBusy(false); }
  }

  useEffect(() => {
    if (speechOutputStatus.status !== "speaking") return;
    let active = true;
    const refresh = () => {
      invoke<SpeechOutputStatus>("get_speech_output_status").then((status) => {
        if (!active) return;
        setSpeechOutputStatus(status);
        if (status.status !== "speaking") setSpeechOutputMessageId(null);
      }).catch((error) => {
        if (active) { setSpeechOutputStatus({ status: "failed", detail: "Speech playback status unavailable: " + String(error) }); setSpeechOutputMessageId(null); }
      });
    };
    const timer = window.setInterval(refresh, 350);
    return () => { active = false; window.clearInterval(timer); };
  }, [speechOutputStatus.status]);
  async function copyMessage(message: Message) {
    try {
      await navigator.clipboard.writeText(message.text);
      setCopiedMessageId(message.id);
      window.setTimeout(() => setCopiedMessageId((current) => current === message.id ? null : current), 1800);
    } catch {
      setRuntimeError("Could not copy this message. Check the app's clipboard permission and try again.");
    }
  }

  function quoteMessage(message: Message) {
    if (!message.text.trim()) return;
    setDraft((current) => current ? current + "\n\n" + message.text : message.text);
    setSection("chat");
  }

  function startNewChat() {
    if (isGenerating) void cancelGeneration();
    setMessages([]);
    setActiveConversationId(null);
    setDraft("");
    setConversationName("A fresh start");
    setContextUsageNotice("");
    setSection("chat");
  }

  async function openConversation(conversation: ConversationSummary) {
    if (isGenerating) return;
    try {
      const saved = await invoke<StoredMessage[]>("get_conversation_messages", { conversationId: conversation.id });
      const storedPersonality = conversationCompanions[String(conversation.id)];
      const restoredPersonality = storedPersonality
        ? resolveConversationCompanion(storedPersonality, companionSettings.profiles.map((profile) => profile.id))
        : personality;
      if (!storedPersonality || restoredPersonality !== storedPersonality || restoredPersonality !== personality) {
        const result = await persistConversationCompanionSelection({
          currentSettings: companionSettings,
          nextSettings: { ...companionSettings, selectedPersonality: restoredPersonality },
          conversationId: conversation.id,
          personalityId: restoredPersonality,
          companions: conversationCompanions,
          persistSettings: persistCompanionSettings,
          persistCompanions: saveConversationCompanions
        });
        if (result.status !== "saved") {
          if (result.status === "mapping-failed") setCompanionNotice("This conversation's companion preference could not be repaired. Its previous selection was restored; try opening it again.");
          else if (result.status === "rollback-failed") setCompanionNotice("This conversation's companion preference could not be repaired, and the previous global selection could not be restored. The conversation was not opened.");
          return;
        }
        setConversationCompanions(result.companions);
      }
      setActiveConversationId(conversation.id);
      setConversationName(conversation.title);
      setMessages(saved.map((message) => ({ id: message.id, role: message.role, text: message.content })));
      setDraft("");
      setRuntimeError("");
      setSection("chat");
    } catch (error) { setRuntimeError(`Could not open conversation: ${String(error)}`); }
  }

  async function renameConversation(conversation: ConversationSummary) {
    const title = window.prompt("Rename conversation", conversation.title);
    if (title === null) return;
    try {
      await invoke<void>("rename_conversation", { conversationId: conversation.id, title });
      const items = await invoke<ConversationSummary[]>("list_conversations");
      setConversations(items);
      if (activeConversationId === conversation.id) setConversationName(title.trim());
    } catch (error) { setRuntimeError(`Could not rename conversation: ${String(error)}`); }
  }

  async function deleteConversation(conversation: ConversationSummary) {
    if (!window.confirm(`Delete “${conversation.title}” and its saved messages from this device?`)) return;
    try {
      await invoke<void>("delete_conversation", { conversationId: conversation.id });
      const nextCompanions = removeConversationCompanion(conversationCompanions, conversation.id);
      const persistedCompanions = persistConversationCompanionMap(nextCompanions, saveConversationCompanions);
      if (persistedCompanions) setConversationCompanions(persistedCompanions);
      else setCompanionNotice("The conversation was deleted, but its companion preference could not be cleared from local app storage.");
      const items = await invoke<ConversationSummary[]>("list_conversations");
      setConversations(items);
      if (activeConversationId === conversation.id) {
        setActiveConversationId(null);
        setMessages([]);
        setConversationName("A fresh start");
      }
    } catch (error) { setRuntimeError(`Could not delete conversation: ${String(error)}`); }
  }

  async function exportConversations() {
    try {
      const json = await invoke<string>("export_conversations");
      const payload: unknown = JSON.parse(json);
      if (!payload || typeof payload !== "object" || Array.isArray(payload)) throw new Error("The conversation export returned an unexpected format.");
      const enriched = { ...(payload as Record<string, unknown>), companionSelections: conversationCompanions };
      const backupJson = JSON.stringify(enriched, null, 2);
      const blob = new Blob([backupJson], { type: "application/json;charset=utf-8" });
      const url = URL.createObjectURL(blob);
      const anchor = document.createElement("a");
      anchor.href = url;
      anchor.download = `midsunday-conversations-${new Date().toISOString().slice(0, 10)}.json`;
      document.body.appendChild(anchor);
      anchor.click();
      anchor.remove();
      URL.revokeObjectURL(url);
      setRuntimeError("");
    } catch (error) {
      setRuntimeError(`Could not export conversations: ${String(error)}`);
    }
  }


  async function importConversations(event: React.ChangeEvent<HTMLInputElement>) {
    const file = event.target.files?.[0];
    event.target.value = "";
    if (!file) return;
    if (isGenerating || importBusy) return;
    if (file.size > 20 * 1024 * 1024) {
      setRuntimeError("That backup is larger than the 20 MB import limit.");
      return;
    }
    setImportBusy(true);
    setRuntimeError("");
    try {
      const json = await file.text();
      let exportedChats: Array<{ id: number; title: string; createdAt: number; updatedAt: number }> = [];
      let importedSelections: Record<string, string> = {};
      try {
        const parsed: unknown = JSON.parse(json);
        if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) {
          const record = parsed as Record<string, unknown>;
          if (Array.isArray(record.conversations)) {
            exportedChats = record.conversations.filter((item): item is { id: number; title: string; createdAt: number; updatedAt: number } =>
              !!item && typeof item === "object" &&
              Number.isSafeInteger((item as Record<string, unknown>).id) &&
              typeof (item as Record<string, unknown>).title === "string" &&
              Number.isSafeInteger((item as Record<string, unknown>).createdAt) &&
              Number.isSafeInteger((item as Record<string, unknown>).updatedAt));
          }
          if (record.companionSelections && typeof record.companionSelections === "object" && !Array.isArray(record.companionSelections)) {
            importedSelections = Object.fromEntries(Object.entries(record.companionSelections as Record<string, unknown>)
              .filter(([id, value]) => /^\d+$/.test(id) && typeof value === "string" && value.length > 0 && value.length <= 128)) as Record<string, string>;
          }
        }
      } catch {
        // The backend reports the canonical validation error for malformed backup JSON.
      }
      const result = await invoke<{ imported: number; skippedDuplicates: number }>("import_conversations", { json });
      const items = await invoke<ConversationSummary[]>("list_conversations");
      if (exportedChats.length > 0 && Object.keys(importedSelections).length > 0) {
        const nextSelections = { ...conversationCompanions };
        for (const exported of exportedChats) {
          const selection = importedSelections[String(exported.id)];
          if (!selection) continue;
          const matches = items.filter((item) => item.title === exported.title && item.createdAt === exported.createdAt && item.updatedAt === exported.updatedAt);
          if (matches.length === 1) nextSelections[String(matches[0].id)] = selection;
        }
        const persistedSelections = persistConversationCompanionMap(nextSelections, saveConversationCompanions);
        if (persistedSelections) setConversationCompanions(persistedSelections);
        else setCompanionNotice("Conversations were imported, but their companion preferences could not be saved in local app storage.");
      }
      setConversations(items);
      if (activeConversationId === null && items.length > 0) {
        const latest = items[0];
        const saved = await invoke<StoredMessage[]>("get_conversation_messages", { conversationId: latest.id });
        setActiveConversationId(latest.id);
        setConversationName(latest.title);
        setMessages(saved.map((message) => ({ id: message.id, role: message.role, text: message.content })));
      }
      setRuntimeError(`Import complete: ${result.imported} imported, ${result.skippedDuplicates} exact duplicates skipped.`);
    } catch (error) {
      setRuntimeError(`Could not import conversation backup: ${String(error)}`);
    } finally {
      setImportBusy(false);
    }
  }

  async function clearAllConversations() {
    if (isGenerating) return;
    if (!window.confirm("Permanently delete every saved conversation and message from this device? Export your history first if you want to keep a copy. This does not delete future personal memories.")) return;
    try {
      await invoke<number>("clear_conversations");
      setConversations([]);
      const clearedCompanions = persistConversationCompanionMap({}, saveConversationCompanions);
      if (clearedCompanions) setConversationCompanions(clearedCompanions);
      else setCompanionNotice("Conversations were deleted, but their saved companion preferences could not be cleared from local app storage.");
      setActiveConversationId(null);
      setMessages([]);
      setConversationName("A fresh start");
      setDraft("");
      setRuntimeError("");
    } catch (error) {
      setRuntimeError(`Could not clear conversation history: ${String(error)}`);
    }
  }

  async function sendMessage(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const pendingVoiceTranscript = pendingVoiceTranscriptRef.current;
    pendingVoiceTranscriptRef.current = null;
    const autoVoiceTurn = voiceConversationAutoTurnPendingRef.current;
    voiceConversationAutoTurnPendingRef.current = false;
    const rejectAutoVoiceTurn = () => {
      if (autoVoiceTurn) {
        voiceConversationAutoTurnInProgressRef.current = false;
        setVoiceConversationAutoState("idle");
      }
    };
    const text = (pendingVoiceTranscript ?? draft).trim();
    if (profileSampleBusy) { rejectAutoVoiceTurn(); setRuntimeError("Wait for the custom personality sample to finish before starting a chat reply."); return; }
    if (benchmarkBusy) { rejectAutoVoiceTurn(); setRuntimeError("A local performance benchmark is running. Finish or cancel it before sending a chat message."); return; }
    if (!text || isGenerating) { rejectAutoVoiceTurn(); return; }
    if (runtimeStatus.status !== "ready") {
      rejectAutoVoiceTurn();
      setRuntimeError("Start a local model from Settings before sending a message.");
      return;
    }

    if (new TextEncoder().encode(text).byteLength > MAX_PROMPT_BYTES) {
      rejectAutoVoiceTurn();
      setRuntimeError("That message is too large. Please keep each message under 32 KB.");
      return;
    }
    const selectedProfile = companionSettings.profiles.find((profile) => personality === "profile:" + profile.id);
    const memoryContext = memoryEnabled ? buildMemoryContext(memories) : "";
    let awarenessContext = "";
    if (awarenessSettings.enabled && awarenessSettings.useInChat) {
      try {
        awarenessContext = await invoke<string>("get_relevant_awareness_context", { query: text });
      } catch (error) {
        rejectAutoVoiceTurn();
        setRuntimeError("Could not retrieve local Awareness context: " + String(error));
        return;
      }
    }
    const effectiveReplyLanguage = resolveReplyLanguagePreference(companionSettings.replyLanguagePreference, companionSettings.regionPreference, navigator.language, Intl.DateTimeFormat().resolvedOptions().timeZone);
    const systemPrompt = selectedProfile
      ? buildCompanionSystemPrompt("profile", selectedProfile.instructions, selectedProfile.name, memoryContext, userProfile.preferredName, userProfile.useName, awarenessContext, companionSettings.companionNickname, effectiveReplyLanguage)
      : buildCompanionSystemPrompt(personality, customPersonality, "", memoryContext, userProfile.preferredName, userProfile.useName, awarenessContext, companionSettings.companionNickname, effectiveReplyLanguage);
    if (new TextEncoder().encode(systemPrompt).byteLength > MAX_SYSTEM_PROMPT_BYTES) {
      rejectAutoVoiceTurn();
      setRuntimeError("The companion instructions and saved memory are too large together. Shorten custom style notes or disable/remove some saved memories.");
      return;
    }
    const contextPlan = buildBoundedHistory(
      messages,
      runtimeStatus.session?.contextTokens ?? Number(contextTokens),
      Number(maxTokens),
      new TextEncoder().encode(systemPrompt).byteLength,
      new TextEncoder().encode(text).byteLength,
    );
    const history = contextPlan.messages;
    setContextUsageNotice("Context estimate: " + contextPlan.estimatedTokens.toLocaleString() + " history tokens selected from a " + contextPlan.budgetTokens.toLocaleString() + " token history budget (" + contextPlan.contextTokens.toLocaleString() + " context tokens). Estimates are approximate; the model tokenizer may differ.");
    let conversationId = activeConversationId;
    try {
      if (conversationId === null) {
        const created = await invoke<ConversationSummary>("create_conversation", { title: text.slice(0, 80) || "New conversation" });
        conversationId = created.id;
        rememberConversationCompanion(created.id, personality);
        setActiveConversationId(created.id);
      }
      await invoke<void>("append_conversation_message", { conversationId, role: "user", content: text });
      setConversations(await invoke<ConversationSummary[]>("list_conversations"));
    } catch (error) {
      rejectAutoVoiceTurn();
      setRuntimeError(`Could not save this conversation locally: ${String(error)}`);
      return;
    }
    if (autoVoiceTurn) voiceConversationAutoTurnInProgressRef.current = true;
    const userId = Date.now();
    const assistantId = userId + 1;
    setMessages((current) => [
      ...current,
      { id: userId, role: "user", text },
      { id: assistantId, role: "assistant", text: "" },
    ]);
    setConversationName(text.length > 28 ? text.slice(0, 28) + "…" : text);
    setDraft("");
    setRuntimeError("");
    setIsGenerating(true);

    let responseText = "";
    let generationSucceeded = false;
    const channel = new Channel<string>();
    channel.onmessage = (delta) => {
      responseText += delta;
      setMessages((current) => current.map((message) =>
        message.id === assistantId ? { ...message, text: message.text + delta } : message
      ));
    };

    try {
      setGenerationMemoryReport(null);
      const memoryReport = await invoke<RuntimeGenerationMemoryReport>("generate_local_response", {
        systemPrompt,
        prompt: text,
        history,
        maxTokens: Number(maxTokens),
        temperature: Number(temperature),
        topP: Number(topP),
        onDelta: channel,
      });
      setGenerationMemoryReport(memoryReport);
      generationSucceeded = true;
    } catch (error) {
      const detail = String(error);
      setMessages((current) => current.map((message) =>
        message.id === assistantId
          ? { ...message, text: message.text || (detail.includes("cancel") ? "Generation stopped." : "I couldn't generate a response. Check the local engine status in Settings.") }
          : message
      ));
      responseText = responseText || (detail.includes("cancel") ? "Generation stopped." : "I couldn't generate a response. Check the local engine status in Settings.");
      setRuntimeError(detail);
    } finally {
      try {
        if (conversationId !== null && responseText.trim()) {
          await invoke<void>("append_conversation_message", { conversationId, role: "assistant", content: responseText });
          setConversations(await invoke<ConversationSummary[]>("list_conversations"));
        }
      } catch (error) {
        setRuntimeError(`The reply appeared, but could not be saved: ${String(error)}`);
      }
      setIsGenerating(false);
      if (autoVoiceTurn) {
        if (generationSucceeded && responseText.trim() && voiceConversationSessionActiveRef.current) {
          await speakVoiceConversationReply(responseText);
        } else {
          voiceConversationAutoTurnInProgressRef.current = false;
          setVoiceConversationAutoState("idle");
        }
      }
    }
  }

  async function speakVoiceConversationReply(text: string) {
    if (!voiceConversationSessionActiveRef.current || !text.trim()) {
      voiceConversationAutoTurnInProgressRef.current = false;
      setVoiceConversationAutoState("idle");
      return;
    }
    setVoiceConversationAutoState("speaking");
    setVoiceConversationNotice("Local AI reply ready. Speaking with the installed offline system voice…");
    setSpeechOutputBusy(true);
    let playbackFinished = false;
    try {
      const started = await invoke<SpeechOutputStatus>("start_speech_output", { text, voiceId: speechOutputVoiceId || null });
      setSpeechOutputStatus(started);
      if (started.status !== "speaking") throw new Error(started.detail || "The system voice did not start.");
      while (voiceConversationSessionActiveRef.current) {
        await new Promise((resolve) => window.setTimeout(resolve, 300));
        const status = await invoke<SpeechOutputStatus>("get_speech_output_status");
        setSpeechOutputStatus(status);
        if (status.status !== "speaking") {
          if (status.status === "failed") throw new Error(status.detail);
          playbackFinished = true;
          break;
        }
      }
    } catch (error) {
      setVoiceConversationNotice("Automatic speech playback failed: " + String(error) + ". Voice Conversation is paused; you can retry or use the Speak button.");
    } finally {
      setSpeechOutputBusy(false);
      voiceConversationAutoTurnInProgressRef.current = false;
    }
    if (!voiceConversationSessionActiveRef.current) return;
    if (!playbackFinished) {
      voiceConversationSessionActiveRef.current = false;
      setVoiceConversationAutoState("idle");
      return;
    }
    setVoiceConversationAutoState("resuming");
    setVoiceConversationNotice("Reply finished. Listening for your next turn…");
    await startVoiceConversation();
  }

  function invalidateLocalSetupCheck() {
    localSetupCheckSequence.current += 1;
    setLocalSetupReadiness(null);
    setLocalSetupBusy(false);
  }

  useEffect(() => {
    if (!speechModelDownloadStatus || !["downloading", "cancelling"].includes(speechModelDownloadStatus.status)) return;
    let active = true;
    const refresh = () => {
      invoke<SpeechModelDownloadStatus>("get_speech_model_download_status")
        .then((status) => { if (active) setSpeechModelDownloadStatus(status); })
        .catch(() => { if (active) setSpeechModelNotice("Could not refresh speech-model download progress."); });
    };
    const timer = window.setInterval(refresh, 500);
    return () => { active = false; window.clearInterval(timer); };
  }, [speechModelDownloadStatus?.status]);

  function jumpToDiagnosticSetting(targetId: "local-ai-settings" | "model-library-settings") {
    const target = document.getElementById(targetId);
    if (!target) return;
    target.scrollIntoView({ behavior: reduceMotion ? "auto" : "smooth", block: "start" });
    target.focus({ preventScroll: true });
  }

  async function runDiagnostics() {
    const requestId = ++diagnosticsRequestSequence.current;
    setDiagnosticsBusy(true);
    setDiagnosticsError("");
    setDiagnosticsSnapshot(null);
    setDiagnosticsExportReviewed(false);
    setDiagnosticsExportStatus("");
    try {
      const snapshot = await withDiagnosticTimeout(
        invoke<DiagnosticsSnapshot>("get_diagnostics_snapshot"),
        15_000,
      );
      if (!isCurrentAsyncRequest(requestId, diagnosticsRequestSequence.current)) return;
      setDiagnosticsSnapshot(snapshot);
      setDiagnosticsExportReviewed(false);
      setDiagnosticsExportStatus("");
    } catch (error) {
      if (!isCurrentAsyncRequest(requestId, diagnosticsRequestSequence.current)) return;
      setDiagnosticsError(
        error instanceof Error && error.message === "Diagnostic operation timed out."
          ? "The local diagnostic check is taking longer than expected. The background check may still finish; you can retry."
          : "The local diagnostic check could not complete. Check that the app is running correctly and try again.",
      );
    } finally {
      if (isCurrentAsyncRequest(requestId, diagnosticsRequestSequence.current)) {
        setDiagnosticsBusy(false);
      }
    }
  }

  async function verifyLocalDatabaseBackup() {
    if (databaseVerifyBusy) return;
    setDatabaseVerifyBusy(true);
    setDatabaseVerifyStatus("");
    setDatabaseVerifyError("");
    try {
      const selected = await open({
        title: "Verify a midSunday SQLite database backup",
        multiple: false,
        directory: false,
        filters: [{ name: "SQLite database backup", extensions: ["sqlite3"] }],
      });
      if (!selected || Array.isArray(selected)) return;
      const result = await invoke<{ valid: boolean; schemaVersion: number; fileSizeBytes: number; conversationCount: number; messageCount: number; savedMemoryCount: number; awarenessItemCount: number; awarenessActivityCount: number; awarenessHistoryCount: number; awarenessSuppressionCount: number; awarenessSuggestionCount: number; appPreferenceCount: number; backupFormatVersion: number | null; createdAt: number | null; appVersion: string | null; detail: string }>("verify_local_database_backup", { filePath: selected });
      const manifestSummary = result.backupFormatVersion !== null && result.createdAt
        ? " Backup format v" + result.backupFormatVersion + ", created " + new Date(result.createdAt * 1000).toLocaleString() + (result.appVersion ? ", by app version " + result.appVersion : "") + "."
        : " This is a legacy backup without an embedded manifest.";
      setDatabaseVerifyStatus(result.detail + " Schema v" + result.schemaVersion + " · " + formatModelSize(result.fileSizeBytes) + "." + manifestSummary + " Inventory: " + result.conversationCount + " conversations, " + result.messageCount + " messages, " + result.savedMemoryCount + " saved memories, " + result.awarenessItemCount + " Awareness items, " + result.awarenessSuggestionCount + " pending learning suggestions, " + result.awarenessHistoryCount + " Awareness history records, " + result.awarenessSuppressionCount + " relearning exclusions, " + result.awarenessActivityCount + " Awareness activity records, and " + result.appPreferenceCount + " app-preference records. The selected file was not changed.");
    } catch (error) {
      setDatabaseVerifyError(typeof error === "string" ? error : "The selected file could not be verified. It was not changed.");
    } finally {
      setDatabaseVerifyBusy(false);
    }
  }

  async function createLocalDatabaseBackup() {
    if (databaseBackupBusy) return;
    setDatabaseBackupBusy(true);
    setDatabaseBackupStatus("");
    setDatabaseBackupError("");
    try {
      const selected = await save({
        title: "Create a local midSunday database backup",
        defaultPath: "midSunday-backup.sqlite3",
        filters: [{ name: "SQLite database backup", extensions: ["sqlite3"] }],
      });
      if (!selected) return;
      await invoke<void>("backup_local_database", { filePath: selected });
      setDatabaseBackupStatus("Verified local backup saved. This SQLite file is not encrypted; keep it private and do not upload or share it.");
    } catch (error) {
      setDatabaseBackupError(typeof error === "string" ? error : "The local backup could not be created. Check the selected location and available disk space.");
    } finally {
      setDatabaseBackupBusy(false);
    }
  }

  async function createEncryptedLocalDatabaseBackup() {
    if (encryptedBackupBusy) return;
    if (encryptedBackupPassword.length < 12) {
      setEncryptedBackupError("Use an encryption password containing at least 12 characters.");
      return;
    }
    if (encryptedBackupPassword !== encryptedBackupPasswordConfirm) {
      setEncryptedBackupError("The password confirmation does not match.");
      return;
    }
    setEncryptedBackupBusy(true);
    setEncryptedBackupStatus("");
    setEncryptedBackupError("");
    try {
      const selected = await save({
        title: "Create a password-protected midSunday backup",
        defaultPath: "midSunday-encrypted-backup.msbackup",
        filters: [{ name: "Encrypted midSunday backup", extensions: ["msbackup"] }],
      });
      if (!selected) return;
      await invoke<void>("create_encrypted_local_database_backup", {
        filePath: selected,
        password: encryptedBackupPassword,
      });
      setEncryptedBackupStatus("Encrypted backup saved and verified. The password is not stored by midSunday; losing it means the backup cannot be opened.");
    } catch (error) {
      setEncryptedBackupError(typeof error === "string" ? error : "The encrypted backup could not be created. Check the selected location and available disk space.");
    } finally {
      setEncryptedBackupPassword("");
      setEncryptedBackupPasswordConfirm("");
      setEncryptedBackupBusy(false);
    }
  }

  async function verifyEncryptedLocalDatabaseBackup() {
    if (encryptedVerifyBusy) return;
    if (encryptedVerifyPassword.length < 12) {
      setEncryptedVerifyError("Enter the password used when this encrypted backup was created.");
      return;
    }
    setEncryptedVerifyBusy(true);
    setEncryptedVerifyStatus("");
    setEncryptedVerifyError("");
    try {
      const selected = await open({
        title: "Verify a password-protected midSunday backup",
        multiple: false,
        directory: false,
        filters: [{ name: "Encrypted midSunday backup", extensions: ["msbackup"] }],
      });
      if (!selected || Array.isArray(selected)) return;
      const result = await invoke<{ valid: boolean; schemaVersion: number; fileSizeBytes: number; conversationCount: number; messageCount: number; savedMemoryCount: number; awarenessItemCount: number; awarenessActivityCount: number; awarenessHistoryCount: number; awarenessSuppressionCount: number; awarenessSuggestionCount: number; appPreferenceCount: number; backupFormatVersion: number | null; createdAt: number | null; appVersion: string | null; detail: string }>("verify_encrypted_local_database_backup", {
        filePath: selected,
        password: encryptedVerifyPassword,
      });
      setEncryptedVerifyStatus(result.detail + " Encrypted container decrypted and authenticated. Schema v" + result.schemaVersion + " · " + formatModelSize(result.fileSizeBytes) + ". Inventory: " + result.conversationCount + " conversations, " + result.messageCount + " messages, " + result.savedMemoryCount + " saved memories, " + result.awarenessItemCount + " Awareness items, " + result.awarenessActivityCount + " Awareness activity records, " + result.awarenessHistoryCount + " Awareness history records, " + result.awarenessSuppressionCount + " relearning exclusions, " + result.awarenessSuggestionCount + " pending learning suggestions, and " + result.appPreferenceCount + " app-preference records. The encrypted source file was not changed.");
    } catch (error) {
      setEncryptedVerifyError(typeof error === "string" ? error : "The encrypted backup could not be verified. The selected file was not changed.");
    } finally {
      setEncryptedVerifyPassword("");
      setEncryptedVerifyBusy(false);
    }
  }

  async function previewEncryptedDatabaseRestore() {
    if (encryptedVerifyBusy) return;
    if (encryptedVerifyPassword.length < 12) {
      setEncryptedVerifyError("Enter the password used when this encrypted backup was created.");
      return;
    }
    setEncryptedVerifyBusy(true);
    setEncryptedVerifyStatus("");
    setEncryptedVerifyError("");
    try {
      const selected = await open({
        title: "Preview encrypted backup restore impact",
        multiple: false,
        directory: false,
        filters: [{ name: "Encrypted midSunday backup", extensions: ["msbackup"] }],
      });
      if (!selected || Array.isArray(selected)) return;
      const result = await invoke<{ backup: { schemaVersion: number; conversationCount: number; messageCount: number; savedMemoryCount: number; awarenessItemCount: number; awarenessActivityCount: number; awarenessHistoryCount: number; awarenessSuppressionCount: number; awarenessSuggestionCount: number; appPreferenceCount: number; createdAt: number | null; appVersion: string | null }; current: { conversationCount: number; messageCount: number; savedMemoryCount: number; awarenessItemCount: number; awarenessActivityCount: number; awarenessHistoryCount: number; awarenessSuppressionCount: number; awarenessSuggestionCount: number; appPreferenceCount: number } }>("preview_encrypted_database_restore", {
        filePath: selected,
        password: encryptedVerifyPassword,
      });
      const b = result.backup;
      const c = result.current;
      const created = b.createdAt ? " Backup created " + new Date(b.createdAt * 1000).toLocaleString() + (b.appVersion ? " by app version " + b.appVersion : "") + "." : "";
      setEncryptedVerifyStatus("Read-only restore impact preview passed. Backup (schema v" + b.schemaVersion + "): " + b.conversationCount + " conversations, " + b.messageCount + " messages, " + b.savedMemoryCount + " saved memories, " + b.awarenessItemCount + " Awareness items, " + b.awarenessActivityCount + " activity records, " + b.awarenessHistoryCount + " history records, " + b.awarenessSuppressionCount + " exclusions, " + b.awarenessSuggestionCount + " suggestions, and " + b.appPreferenceCount + " preferences. Current device: " + c.conversationCount + " conversations, " + c.messageCount + " messages, " + c.savedMemoryCount + " saved memories, " + c.awarenessItemCount + " Awareness items, " + c.awarenessActivityCount + " activity records, " + c.awarenessHistoryCount + " history records, " + c.awarenessSuppressionCount + " exclusions, " + c.awarenessSuggestionCount + " suggestions, and " + c.appPreferenceCount + " preferences." + created + " A real restore would replace this current database content; no data was changed. Restore is not enabled yet.");
    } catch (error) {
      setEncryptedVerifyError(typeof error === "string" ? error : "The restore impact preview could not be completed. No data was changed.");
    } finally {
      setEncryptedVerifyPassword("");
      setEncryptedVerifyBusy(false);
    }
  }

  async function exportDiagnosticsReport() {
    if (!diagnosticsSnapshot || !diagnosticsExportReviewed || diagnosticsExportBusy) return;
    setDiagnosticsExportBusy(true);
    setDiagnosticsExportStatus("");
    setDiagnosticsError("");
    try {
      const selected = await save({
        title: "Save midSunday diagnostic report",
        defaultPath: "midSunday-diagnostics.json",
        filters: [{ name: "JSON diagnostic report", extensions: ["json"] }],
      });
      if (!selected) return;
      await invoke<void>("export_diagnostics_report", { filePath: selected, snapshot: diagnosticsSnapshot });
      setDiagnosticsExportStatus("Diagnostic report saved locally. Review it before sharing; it contains system and health-check details.");
    } catch {
      setDiagnosticsError("The diagnostic report could not be saved. Check the selected location and available disk space.");
    } finally {
      setDiagnosticsExportBusy(false);
    }
  }

  async function checkLocalSetup() {
    const checkSequence = ++localSetupCheckSequence.current;
    setLocalSetupBusy(true);
    setRuntimeError("");
    try {
      const result = await invoke<LocalSetupReadiness>("check_local_setup", {
        executablePath: executablePath.trim(),
        modelPath: modelPath.trim(),
      });
      if (checkSequence === localSetupCheckSequence.current) setLocalSetupReadiness(result);
    } catch (error) {
      if (checkSequence === localSetupCheckSequence.current) setRuntimeError("Could not check local setup files: " + String(error));
    } finally {
      if (checkSequence === localSetupCheckSequence.current) setLocalSetupBusy(false);
    }
  }

  async function browseForExecutable() {
    try {
      const selected = await open({ multiple: false, directory: false, title: "Select llama-server executable" });
      if (typeof selected === "string") { setExecutablePath(selected); invalidateLocalSetupCheck(); }
    } catch (error) { setRuntimeError(`Could not open the file picker: ${String(error)}`); }
  }

  async function browseForModel() {
    try {
      const selected = await open({ multiple: false, directory: false, title: "Select GGUF model file", filters: [{ name: "GGUF model", extensions: ["gguf"] }] });
      if (typeof selected === "string") { setModelPath(selected); invalidateLocalSetupCheck(); const fileName = selected.split(/[\\/]/).pop() ?? "Local model"; setModelDisplayName(fileName.replace(/\.gguf$/i, "")); }
    } catch (error) { setRuntimeError(`Could not open the file picker: ${String(error)}`); }
  }


  async function registerLocalModel() {
    if (!modelPath.trim()) { setRuntimeError("Choose an existing GGUF file first."); return; }
    if (!modelDisplayName.trim()) { setRuntimeError("Give this model a name before adding it to the library."); return; }
    setModelCatalogBusy(true); setRuntimeError("");
    try {
      const model = await invoke<LocalModel>("register_local_model", { filePath: modelPath.trim(), displayName: modelDisplayName.trim(), source: modelSource.trim(), license: modelLicense.trim() });
      setLocalModels(await invoke<LocalModel[]>("list_local_models")); setModelPath(model.filePath); invalidateLocalSetupCheck();
    } catch (error) { setRuntimeError(String(error)); }
    finally { setModelCatalogBusy(false); }
  }
  async function refreshSpeechModelManager() {
    const [snapshot, downloadStatus] = await Promise.all([
      invoke<SpeechModelCatalogSnapshot>("get_speech_model_catalog"),
      invoke<SpeechModelDownloadStatus>("get_speech_model_download_status"),
    ]);
    setSpeechModelCatalog(snapshot);
    setSpeechModelDownloadStatus(downloadStatus);
  }

  async function downloadSpeechModel(model: SpeechModelDescriptor) {
    if (speechModelBusy || speechModelCatalog?.models.some((installed) => installed.id === model.id)) return;
    const approved = window.confirm(
      `Download ${model.displayName}?\n\nDownload size: ${formatModelSize(model.sizeBytes)}\nSource: ${model.source}\nLicence: ${model.license}\nDestination: ${speechModelCatalog?.storageDirectory ?? "the local midSunday speech-model folder"}\n\nThe file will be stored on this device and SHA-256 checked before installation. If a connection is interrupted or you cancel, the partial download is kept locally so Retry can continue where supported. No microphone audio is uploaded.`
    );
    if (!approved) return;
    setSpeechModelBusy(true);
    setSpeechModelDownloadStatus({ status: "downloading", modelId: model.id, downloadedBytes: 0, totalBytes: model.sizeBytes, percent: 0, detail: "Preparing the approved model download or checking saved progress…" });
    setSpeechModelNotice("Starting the selected speech-model download…");
    try {
      const snapshot = await invoke<SpeechModelCatalogSnapshot>("download_speech_model", { modelId: model.id, confirmed: true });
      setSpeechModelCatalog(snapshot);
      const status = await invoke<SpeechModelDownloadStatus>("get_speech_model_download_status");
      setSpeechModelDownloadStatus(status);
      setSpeechModelNotice(status.detail);
    } catch (error) {
      setSpeechModelNotice("Speech-model download failed: " + String(error));
      try { setSpeechModelDownloadStatus(await invoke<SpeechModelDownloadStatus>("get_speech_model_download_status")); } catch { /* keep the download error visible */ }
    } finally {
      setSpeechModelBusy(false);
      try { await refreshSpeechModelManager(); } catch { /* retain the last known catalogue */ }
    }
  }

  async function cancelSpeechModelDownload() {
    try {
      setSpeechModelDownloadStatus(await invoke<SpeechModelDownloadStatus>("cancel_speech_model_download"));
      setSpeechModelNotice("Cancellation requested. Download progress will be saved locally for a later retry.");
    } catch (error) { setSpeechModelNotice("Could not cancel the speech-model download: " + String(error)); }
  }

  async function importSpeechModel() {
    try {
      const selected = await open({ multiple: false, directory: false, title: "Select an existing Whisper speech model", filters: [{ name: "Whisper ggml model", extensions: ["bin", "ggml"] }] });
      if (typeof selected !== "string") return;
      const fileName = selected.split(/[\\/]/).pop() ?? "Imported speech model";
      setSpeechModelBusy(true);
      setSpeechModelNotice("Copying and fingerprinting the selected local speech model…");
      const snapshot = await invoke<SpeechModelCatalogSnapshot>("import_speech_model", { filePath: selected, displayName: fileName.replace(/\.(bin|ggml)$/i, "") });
      setSpeechModelCatalog(snapshot);
      setSpeechModelNotice("Speech model imported into the local model folder. Its file fingerprint is recorded; compatibility is checked when Whisper loads it.");
    } catch (error) { setSpeechModelNotice("Could not import the speech model: " + String(error)); }
    finally { setSpeechModelBusy(false); }
  }

  async function chooseSpeechModelStorageDirectory() {
    try {
      const selected = await open({ multiple: false, directory: true, title: "Choose where midSunday stores speech models" });
      if (typeof selected !== "string") return;
      const snapshot = await invoke<SpeechModelCatalogSnapshot>("set_speech_model_storage_directory", { path: selected });
      setSpeechModelCatalog(snapshot);
      setSpeechModelNotice("Future speech-model downloads and imports will use the selected folder. Existing models stay where they are.");
    } catch (error) { setSpeechModelNotice("Could not change the speech-model folder: " + String(error)); }
  }

  async function selectSpeechModel(modelId: string | null) {
    try {
      const snapshot = await invoke<SpeechModelCatalogSnapshot>("set_selected_speech_model", { modelId });
      setSpeechModelCatalog(snapshot);
      setSpeechModelNotice(modelId ? "Default local speech-recognition model saved." : "No default speech-recognition model is selected.");
    } catch (error) { setSpeechModelNotice("Could not save the selected speech model: " + String(error)); }
  }

  async function verifySpeechModel(model: SpeechModel) {
    setSpeechModelBusy(true);
    try {
      const result = await invoke<SpeechModelVerification>("verify_speech_model", { id: model.id });
      setSpeechModelVerifications((current) => ({ ...current, [model.id]: result }));
    } catch (error) { setSpeechModelNotice("Could not verify this speech model: " + String(error)); }
    finally { setSpeechModelBusy(false); }
  }

  async function removeSpeechModel(model: SpeechModel) {
    const approved = window.confirm(`Delete ${model.displayName} from this device?\n\nThis permanently deletes the speech-model file from its managed storage folder and removes its catalogue record. It does not delete conversations or audio.`);
    if (!approved) return;
    setSpeechModelBusy(true);
    try {
      const snapshot = await invoke<SpeechModelCatalogSnapshot>("remove_speech_model", { id: model.id, confirmed: true });
      setSpeechModelCatalog(snapshot);
      setSpeechModelVerifications((current) => { const next = { ...current }; delete next[model.id]; return next; });
      setSpeechModelNotice("Speech model file and catalogue entry removed.");
    } catch (error) { setSpeechModelNotice("Could not remove this speech model: " + String(error)); }
    finally { setSpeechModelBusy(false); }
  }

  async function refreshAudioDevices() {
    try {
      const inventory = await invoke<AudioDeviceInventory>("list_audio_input_devices");
      setAudioDevices(inventory.devices);
      if (selectedAudioDeviceId && !inventory.devices.some((device) => device.deviceId === selectedAudioDeviceId)) setSelectedAudioDeviceId("");
      const message = inventory.devices.length
        ? `Found ${inventory.devices.length} microphone input device(s). Device discovery does not activate the microphone.`
        : "No microphone input devices were found. Connect a microphone or check the operating-system audio settings.";
      setSpeechCaptureNotice(message);
      setVoiceConversationNotice(message);
    } catch (error) {
      const message = "Could not list microphone devices: " + String(error);
      setSpeechCaptureNotice(message);
      setVoiceConversationNotice(message);
    }
  }

  async function startSpeechCapture() {
    if (speechCaptureBusy || !nativePrivacyGateReady || !voicePreferences.microphonePrivacyEnabled || !voicePreferences.pushToTalkEnabled) {
      setSpeechCaptureNotice("Enable the master microphone gate and Push-to-Talk in Settings before starting.");
      return;
    }
    setSpeechCaptureBusy(true);
    setSpeechTranscript(null);
    setSpeechTranscriptDraft("");
    setSpeechCaptureNotice("Requesting microphone access from the operating system…");
    try {
      const status = await invoke<AudioCaptureStatus>("start_audio_capture", { deviceId: selectedAudioDeviceId || null, maxDurationSeconds: speechCaptureDuration });
      setAudioCaptureStatus(status);
      setSpeechCaptureNotice(status.message ?? "Microphone is active. Speak now.");
    } catch (error) {
      setSpeechCaptureNotice("Could not start microphone capture: " + String(error));
      try { setAudioCaptureStatus(await invoke<AudioCaptureStatus>("get_audio_capture_status")); } catch { /* Keep the capture error visible. */ }
    } finally { setSpeechCaptureBusy(false); }
  }

  async function stopSpeechCapture() {
    setSpeechCaptureBusy(true);
    try {
      const status = await invoke<AudioCaptureStatus>("stop_audio_capture");
      setAudioCaptureStatus(status);
      setSpeechCaptureNotice(status.audioReady ? "Capture stopped. Your audio is held briefly in memory and is ready for local transcription." : status.message ?? "Capture stopped. No completed audio is available.");
    } catch (error) { setSpeechCaptureNotice("Could not stop microphone capture: " + String(error)); }
    finally { setSpeechCaptureBusy(false); }
  }

  async function cancelSpeechCapture() {
    setSpeechCaptureBusy(true);
    try {
      setAudioCaptureStatus(await invoke<AudioCaptureStatus>("cancel_audio_capture"));
      setSpeechCaptureNotice("Capture cancelled. The temporary audio buffer was discarded.");
    } catch (error) { setSpeechCaptureNotice("Could not cancel microphone capture: " + String(error)); }
    finally { setSpeechCaptureBusy(false); }
  }

  async function startAwarenessCapture(){
    if(awarenessCaptureBusy||!nativePrivacyGateReady||!voicePreferences.microphonePrivacyEnabled||!voicePreferences.awarenessEnabled){setAwarenessCaptureNotice("Enable the master microphone privacy gate and Awareness mode in Settings first.");return;}
    if(voiceConversationStatus&&["listening","processing","transcribing"].includes(voiceConversationStatus.status)){setAwarenessCaptureNotice("Stop Voice Conversation before starting Awareness; only one voice mode may use the microphone at a time.");return;}
    setAwarenessCaptureBusy(true);setAwarenessCaptureNotice("Requesting microphone access for local Awareness…");
    try{const status=await invoke<AwarenessCaptureStatus>("start_awareness_capture",{deviceId:selectedAudioDeviceId||null});setAwarenessCaptureStatus(status);setAwarenessCaptureNotice(status.message??"Awareness started.");}
    catch(error){setAwarenessCaptureNotice("Could not start Awareness: "+String(error));try{setAwarenessCaptureStatus(await invoke<AwarenessCaptureStatus>("get_awareness_capture_status"));}catch{/* Keep the start error visible. */}}
    finally{setAwarenessCaptureBusy(false);}
  }
  async function stopAwarenessCapture(){setAwarenessCaptureBusy(true);try{const status=await invoke<AwarenessCaptureStatus>("stop_awareness_capture");setAwarenessCaptureStatus(status);setAwarenessCaptureNotice(status.message??"Awareness stopped.");}catch(error){setAwarenessCaptureNotice("Could not stop Awareness cleanly: "+String(error));}finally{setAwarenessCaptureBusy(false);}}
  useEffect(()=>{let active=true;invoke<AwarenessCaptureStatus>("get_awareness_capture_status").then(status=>{if(active)setAwarenessCaptureStatus(status);}).catch(()=>{if(active)setAwarenessCaptureNotice("Awareness status is unavailable.");});return()=>{active=false;};},[]);
  useEffect(()=>{if(awarenessCaptureStatus?.status!=="listening")return;let active=true;let inFlight=false;const refresh=()=>{if(inFlight)return;inFlight=true;invoke<AwarenessCaptureStatus>("get_awareness_capture_status").then(status=>{if(!active)return;setAwarenessCaptureStatus(status);setAwarenessCaptureNotice(status.message??"Awareness status updated.");}).catch(error=>{if(active)setAwarenessCaptureNotice("Could not refresh Awareness status: "+String(error));}).finally(()=>{inFlight=false;});};const timer=window.setInterval(refresh,500);return()=>{active=false;window.clearInterval(timer);};},[awarenessCaptureStatus?.status]);
  useEffect(() => {
    try { window.localStorage.setItem(AWARENESS_SHORTCUT_STORAGE_KEY, awarenessShortcut); }
    catch { setAwarenessShortcutNotice("This shortcut choice is active for this session but could not be saved locally."); }
  }, [awarenessShortcut]);
  useEffect(() => {
    awarenessShortcutActionRef.current = () => {
      if (awarenessCaptureBusy) return;
      if (awarenessCaptureStatus?.status === "listening") void stopAwarenessCapture();
      else void startAwarenessCapture();
    };
  }, [awarenessCaptureBusy, awarenessCaptureStatus?.status, nativePrivacyGateReady, voicePreferences.microphonePrivacyEnabled, voicePreferences.awarenessEnabled, voiceConversationStatus?.status, selectedAudioDeviceId]);
  useEffect(() => {
    const choice = getAwarenessShortcutChoice(awarenessShortcut);
    if (!choice.shortcut) {
      setAwarenessShortcutNotice("Global shortcut disabled. Use the Home Awareness control to start or stop capture.");
      return;
    }
    let disposed = false;
    let registered = false;
    void registerGlobalShortcut(choice.shortcut, (event) => {
      if (event.state === "Pressed") awarenessShortcutActionRef.current();
    }).then(() => {
      registered = true;
      if (disposed) {
        void unregisterGlobalShortcut(choice.shortcut!).catch(() => {});
        return;
      }
      setAwarenessShortcutNotice("Global shortcut active: " + choice.label + ". It uses the same native microphone privacy gates as the Home control.");
    }).catch((error) => {
      if (!disposed) setAwarenessShortcutNotice("Could not register " + choice.label + ". It may already be in use by another application. " + String(error));
    });
    return () => {
      disposed = true;
      if (registered) void unregisterGlobalShortcut(choice.shortcut!).catch(() => {});
    };
  }, [awarenessShortcut]);

  async function startVoiceConversation() {
    if (voiceConversationBusy || !nativePrivacyGateReady || !voicePreferences.microphonePrivacyEnabled || !voicePreferences.voiceConversationEnabled) {
      setVoiceConversationNotice("Enable the master microphone privacy gate and Voice Conversation in Settings first.");
      return;
    }
    if (!speechModelCatalog?.selectedModelId) {
      setVoiceConversationNotice("Select an installed Whisper model in Settings → Speech Model Manager first.");
      return;
    }
    const startSequence = ++voiceConversationStartSequenceRef.current;
    setVoiceConversationBusy(true);
    setVoiceConversationTranscriptDraft("");
    setVoiceConversationNotice("Requesting microphone access for Voice Conversation…");
    try {
      const status = await invoke<VoiceConversationCaptureStatus>("start_voice_conversation_capture", {
        deviceId: selectedAudioDeviceId || null,
        languageHint: speechLanguage === "auto" ? null : speechLanguage,
      });
      if (startSequence !== voiceConversationStartSequenceRef.current) {
        const stopped = await invoke<VoiceConversationCaptureStatus>("stop_voice_conversation_capture");
        setVoiceConversationStatus(stopped);
        setVoiceConversationNotice("Voice Conversation start was cancelled because its privacy settings changed.");
        return;
      }
      voiceConversationSessionActiveRef.current = true;
      setVoiceConversationStatus(status);
      setVoiceConversationAutoState("idle");
      setVoiceConversationNotice(status.message ?? "Voice Conversation microphone started.");
    } catch (error) {
      voiceConversationSessionActiveRef.current = false;
      setVoiceConversationAutoState("idle");
      setVoiceConversationNotice("Could not start Voice Conversation: " + String(error));
      try { setVoiceConversationStatus(await invoke<VoiceConversationCaptureStatus>("get_voice_conversation_capture_status")); } catch { /* Keep the start error visible. */ }
    } finally { setVoiceConversationBusy(false); }
  }

  async function stopVoiceConversation() {
    voiceConversationStartSequenceRef.current += 1;
    voiceConversationSessionActiveRef.current = false;
    voiceConversationAutoTurnPendingRef.current = false;
    if (voiceConversationAutoTurnInProgressRef.current) void cancelGeneration();
    voiceConversationAutoTurnInProgressRef.current = false;
    setVoiceConversationAutoState("idle");
    setVoiceConversationBusy(true);
    try {
      const [, status] = await Promise.all([
        invoke<SpeechOutputStatus>("stop_speech_output").then(setSpeechOutputStatus),
        invoke<VoiceConversationCaptureStatus>("stop_voice_conversation_capture"),
      ]);
      setVoiceConversationStatus(status);
      setVoiceConversationNotice("Voice Conversation stopped. Any transcript already shown remains available for review.");
    } catch (error) { setVoiceConversationNotice("Could not stop Voice Conversation cleanly: " + String(error)); }
    finally { setVoiceConversationBusy(false); }
  }

  useEffect(() => {
    const activeStatuses = ["listening", "processing", "transcribing"];
    if (!voiceConversationStatus || !activeStatuses.includes(voiceConversationStatus.status)) return;
    let active = true;
    let inFlight = false;
    const refresh = () => {
      if (inFlight) return;
      inFlight = true;
      invoke<VoiceConversationCaptureStatus>("get_voice_conversation_capture_status")
        .then((status) => {
          if (!active) return;
          setVoiceConversationStatus(status);
          if (status.status === "failed" || status.status === "transcription_failed") {
            // A native stream/worker/transcription failure is terminal. Stop treating
            // the session as live so the user can refresh devices and retry cleanly.
            voiceConversationSessionActiveRef.current = false;
            voiceConversationAutoTurnPendingRef.current = false;
            voiceConversationAutoTurnInProgressRef.current = false;
            pendingVoiceTranscriptRef.current = null;
            setVoiceConversationAutoState("idle");
            setVoiceConversationNotice(status.transcriptionError
              ? "Local transcription failed: " + status.transcriptionError + " The incomplete turn was discarded; refresh microphones and retry."
              : (status.message ?? "Voice capture stopped. Refresh microphones and retry."));
            return;
          }
          if (status.transcript) {
            setVoiceConversationTranscriptDraft(status.transcript);
            if (status.status === "transcribed" && voiceConversationSessionActiveRef.current
              && !voiceConversationAutoTurnPendingRef.current && !voiceConversationAutoTurnInProgressRef.current) {
              if (runtimeStatus.status !== "ready" || isGenerating) {
                setVoiceConversationNotice("Speech was recognised locally. Start the local AI model or finish the current reply, then use the transcript manually.");
              } else if (chatFormRef.current) {
                voiceConversationAutoTurnPendingRef.current = true;
                setVoiceConversationAutoState("responding");
                pendingVoiceTranscriptRef.current = status.transcript.trim();
                setVoiceConversationNotice("Speech recognised. Sending it to the local AI for a reply…");
                chatFormRef.current.requestSubmit();
              } else {
                setVoiceConversationNotice("Speech recognised locally, but the chat composer is unavailable. Use the transcript manually.");
              }
            } else if (status.status !== "transcribed") {
              setVoiceConversationNotice("Speech detected. Transcribing locally with the selected Whisper model.");
            }
          } else if (status.transcriptionError) {
            setVoiceConversationNotice("Local transcription failed: " + status.transcriptionError);
          } else if (status.message) setVoiceConversationNotice(status.message);
        })
        .catch((error) => { if (active) setVoiceConversationNotice("Could not refresh Voice Conversation status: " + String(error)); })
        .finally(() => { inFlight = false; });
    };
    const timer = window.setInterval(refresh, 350);
    return () => { active = false; window.clearInterval(timer); };
  }, [voiceConversationStatus?.status]);

  async function transcribeSpeechCapture() {
    if (speechTranscriptionBusy || !audioCaptureStatus?.audioReady) return;
    if (!speechModelCatalog?.selectedModelId) {
      setSpeechCaptureNotice("Select an installed Whisper model in Settings → Speech Model Manager first.");
      return;
    }
    setSpeechTranscriptionBusy(true);
    setSpeechCaptureNotice("Transcribing on this device. No audio is sent to a remote service.");
    try {
      const result = await invoke<SpeechTranscription>("transcribe_completed_audio", { languageHint: speechLanguage === "auto" ? null : speechLanguage });
      setSpeechTranscript(result);
      setSpeechTranscriptDraft(result.text.trim());
      setAudioCaptureStatus(await invoke<AudioCaptureStatus>("get_audio_capture_status"));
      setSpeechCaptureNotice(result.text.trim() ? "Local transcription complete. Review and edit the words before adding them to your message." : "Transcription completed, but no speech was recognised. Try a clearer recording.");
    } catch (error) {
      setSpeechCaptureNotice("Local transcription failed: " + String(error) + ". Check that the selected model is valid and installed.");
      try { setAudioCaptureStatus(await invoke<AudioCaptureStatus>("get_audio_capture_status")); } catch { /* Keep the transcription error visible. */ }
    } finally { setSpeechTranscriptionBusy(false); }
  }

  useEffect(() => {
    let active = true;
    invoke<AudioCaptureStatus>("get_audio_capture_status")
      .then((status) => { if (active) setAudioCaptureStatus(status); })
      .catch(() => { if (active) setSpeechCaptureNotice("Microphone status is unavailable until the native audio service responds."); });
    return () => { active = false; };
  }, []);

  useEffect(() => {
    if (audioCaptureStatus?.status !== "listening") return;
    let active = true;
    const refresh = () => {
      invoke<AudioCaptureStatus>("get_audio_capture_status").then((status) => {
        if (!active) return;
        setAudioCaptureStatus(status);
        if (status.status === "completed" && status.audioReady) setSpeechCaptureNotice("The selected recording limit was reached. Your audio is ready for local transcription.");
        else if (status.status === "listening" && status.message && status.message !== "Microphone is active.") setSpeechCaptureNotice(status.message);
        else if (status.status === "failed" && status.message) setSpeechCaptureNotice(status.message);
      }).catch((error) => { if (active) setSpeechCaptureNotice("Could not refresh microphone status: " + String(error)); });
    };
    const timer = window.setInterval(refresh, 350);
    return () => { active = false; window.clearInterval(timer); };
  }, [audioCaptureStatus?.status]);

  async function verifyLocalModel(model: LocalModel) {
    setVerifyingModelId(model.id);
    setRuntimeError("");
    try {
      const result = await invoke<ModelVerification>("verify_local_model", { id: model.id });
      setModelVerifications((current) => ({ ...current, [model.id]: result }));
    } catch (error) {
      setRuntimeError(`Could not verify ${model.displayName}: ${String(error)}`);
    } finally {
      setVerifyingModelId(null);
    }
  }
  async function auditLocalModelLibrary() {
    if (localModels.length === 0 || modelAuditBusy || verifyingModelId !== null) return;
    setModelAuditBusy(true);
    setRuntimeError("");
    setModelAuditReport(null);
    try {
      const report = await invoke<ModelAuditReport>("audit_local_models");
      setModelAuditReport(report);
      setModelVerifications(Object.fromEntries(report.results.map((entry) => [entry.modelId, entry.verification])));
    } catch (error) {
      setRuntimeError("Could not complete the model library audit: " + String(error));
    } finally {
      setModelAuditBusy(false);
    }
  }
  async function inspectLocalModel(model: LocalModel) {
    setInspectingModelId(model.id); setRuntimeError("");
    try { const metadata = await invoke<GgufMetadata>("inspect_gguf_metadata", { filePath: model.filePath }); setModelMetadata((current) => ({ ...current, [model.id]: metadata })); }
    catch (error) { setRuntimeError(`Could not inspect ${model.displayName}: ${String(error)}`); }
    finally { setInspectingModelId(null); }
  }
  async function analyseLocalModelTensors(model: LocalModel) {
    setAnalysingTensorModelId(model.id); setRuntimeError("");
    try { const result = await invoke<TensorStorageAnalysis>("analyse_gguf_tensor_storage", { filePath: model.filePath }); setModelTensorAnalyses((current) => ({ ...current, [model.id]: result })); }
    catch (error) { setRuntimeError(`Could not analyse tensor storage for ${model.displayName}: ${String(error)}`); }
    finally { setAnalysingTensorModelId(null); }
  }
  async function estimateLocalModelKvCache(model: LocalModel) {
    const parsedContext = Number(contextTokens);
    if (!Number.isInteger(parsedContext) || parsedContext < 512 || parsedContext > 32768) {
      setRuntimeError("Set a valid context length from 512 to 32,768 tokens before estimating."); return;
    }
    setEstimatingKvCacheModelId(model.id); setRuntimeError("");
    try {
      const estimate = await invoke<KvCacheEstimate>("estimate_gguf_kv_cache", { filePath: model.filePath, contextTokens: parsedContext });
      setModelKvCacheEstimates((current) => ({ ...current, [model.id]: estimate }));
    } catch (error) { setRuntimeError(`Could not estimate KV cache for ${model.displayName}: ${String(error)}`); }
    finally { setEstimatingKvCacheModelId(null); }
  }
  async function assessLocalModelMemory(model: LocalModel) {
    const parsedContext = Number(contextTokens);
    if (!Number.isInteger(parsedContext) || parsedContext < 512 || parsedContext > 32768) {
      setRuntimeError("Set a valid context length from 512 to 32,768 tokens before assessing memory evidence."); return;
    }
    setAssessingMemoryModelId(model.id); setRuntimeError("");
    try {
      const report = await invoke<ModelMemoryEvidence>("assess_gguf_memory_evidence", { filePath: model.filePath, contextTokens: parsedContext });
      setModelMemoryEvidence((current) => ({ ...current, [model.id]: report }));
    } catch (error) { setRuntimeError(`Could not assess memory evidence for ${model.displayName}: ${String(error)}`); }
    finally { setAssessingMemoryModelId(null); }
  }
  async function removeLocalModel(model: LocalModel) {
    if (!window.confirm(`Remove "${model.displayName}" from the midSunday library? The GGUF file itself will not be deleted.`)) return;
    try { await invoke<boolean>("remove_local_model", { id: model.id }); setLocalModels(await invoke<LocalModel[]>("list_local_models")); }
    catch (error) { setRuntimeError(`Could not remove model from the library: ${String(error)}`); }
  }
  function formatModelSize(bytes: number) {
    if (bytes >= 1024 ** 3) return `${(bytes / 1024 ** 3).toFixed(2)} GB`;
    if (bytes >= 1024 ** 2) return `${(bytes / 1024 ** 2).toFixed(1)} MB`;
    return `${bytes.toLocaleString()} bytes`;
  }

  function formatDuration(totalSeconds: number) {
    const seconds = Math.max(0, Math.floor(totalSeconds));
    const hours = Math.floor(seconds / 3600);
    const minutes = Math.floor((seconds % 3600) / 60);
    const remainder = seconds % 60;
    if (hours > 0) return `${hours}h ${minutes}m ${remainder}s`;
    if (minutes > 0) return `${minutes}m ${remainder}s`;
    return `${remainder}s`;
  }

  function formatTransferRate(bytesPerSecond: number | null) {
    if (bytesPerSecond === null) return "Warming up…";
    if (bytesPerSecond >= 1024 ** 2) return `${(bytesPerSecond / 1024 ** 2).toFixed(2)} MB/s`;
    if (bytesPerSecond >= 1024) return `${(bytesPerSecond / 1024).toFixed(1)} KB/s`;
    return `${bytesPerSecond.toLocaleString()} B/s`;
  }

  function monitorHistoryGapBefore(index: number) {
    if (index <= 0) return 0;
    const elapsedMs = monitorHistory[index].capturedAtUnixMillis - monitorHistory[index - 1].capturedAtUnixMillis;
    if (!Number.isFinite(elapsedMs) || elapsedMs <= 2250) return 0;
    return Math.min(18, Math.max(4, ((elapsedMs - 2250) / 1000) * 4));
  }

  function monitorHistorySampleTitle(index: number, detail: string) {
    const point = monitorHistory[index];
    const previous = index > 0 ? monitorHistory[index - 1] : null;
    const elapsedMs = previous ? point.capturedAtUnixMillis - previous.capturedAtUnixMillis : 0;
    const delay = elapsedMs > 2250 ? " · " + (elapsedMs / 1000).toFixed(1) + "s since previous sample" : "";
    return new Date(point.capturedAtUnixMillis).toLocaleTimeString() + " · " + detail + delay;
  }

  function exportMonitorHistoryCsv() {
    if (monitorHistory.length === 0) return;
    const adapters = liveMetrics?.gpu.adapters ?? [];
    const gpuLabels = [...new Set(monitorHistory.flatMap((point) => Object.keys(point.gpu)))];
    const coreCount = Math.max(0, ...monitorHistory.map((point) => point.coreCount));
    const memoryLabel = (label: string) => {
      const adapter = adapters.find((item) => item.label === label);
      if (adapter?.memoryKind === "metal_working_set") return "recommended working set (%)";
      if (adapter?.source.includes("NVIDIA NVML")) return "framebuffer allocation (%)";
      return "GPU memory allocation (%)";
    };
    const columns = [
      "Captured at (local)",
      "Captured at (UTC)",
      "Elapsed since previous sample (ms)",
      "Delayed interval (>2250 ms)",
      "CPU utilisation (%)",
      ...Array.from({ length: coreCount }, (_, index) => "Logical processor " + (index + 1) + " utilisation (%)"),
      "System RAM utilisation (%)",
      "System RAM used (bytes)",
      "System RAM available (bytes)",
      "System RAM total capacity (bytes)",
      "Reported storage volume count",
      ...Array.from({ length: Math.min(16, Math.max(0, ...monitorHistory.map((point) => point.storageVolumeCount))) }, (_, index) => {
        const rank = index + 1;
        return [`Storage capacity rank ${rank} total (bytes)`, `Storage capacity rank ${rank} used (bytes)`, `Storage capacity rank ${rank} available (bytes)`, `Storage capacity rank ${rank} used (%)`, `Storage capacity rank ${rank} state`];
      }).flat(),
      "Battery charge (%)",
      "Battery state",
      "CPU telemetry state",
      "midSunday process memory telemetry state",
      "GPU telemetry state",
      "Reported GPU adapter count",
      "Network interface count",
      "Network telemetry state",
      "Reported system disk count",
      "System disk telemetry state",
      "midSunday process disk I/O telemetry state",
      "midSunday resident memory (bytes)",
      "midSunday virtual address space (bytes)",
      "midSunday process disk read (bytes/s)",
      "midSunday process disk write (bytes/s)",
      "Network download (bytes/s)",
      "Network upload (bytes/s)",
      "System disk read (bytes/s)",
      "System disk write (bytes/s)",
      ...gpuLabels.flatMap((label) => {
        const adapter = adapters.find((item) => item.label === label);
        const source = adapter?.source ? " · " + adapter.source : "";
        return [label + source + " utilisation (%)", label + " " + memoryLabel(label)];
      }),
    ];
    const cell = (value: string | number | null) => {
      if (value === null || (typeof value === "number" && !Number.isFinite(value))) return "";
      const raw = String(value);
      const safe = typeof value === "string" && /^[\s]*[=+\-@]/.test(raw) ? "'" + raw : raw;
      return '"' + safe.replace(/"/g, '""') + '"';
    };
    const rows = monitorHistory.map((point, index) => {
      const previous = index > 0 ? monitorHistory[index - 1] : null;
      const elapsedMs = previous ? point.capturedAtUnixMillis - previous.capturedAtUnixMillis : null;
      const validElapsedMs = elapsedMs !== null && Number.isFinite(elapsedMs) && elapsedMs > 0 ? elapsedMs : null;
      return [
      new Date(point.capturedAtUnixMillis).toLocaleString(),
      new Date(point.capturedAtUnixMillis).toISOString(),
      validElapsedMs,
      validElapsedMs === null ? null : validElapsedMs > 2250 ? "Yes" : "No",
      point.cpu,
      ...Array.from({ length: coreCount }, (_, index) => point.coreCount === coreCount ? (point.cores[index] ?? null) : null),
      point.ram,
      point.systemUsedMemoryBytes,
      point.systemAvailableMemoryBytes,
      point.systemTotalMemoryBytes,
      point.storageVolumeCount,
      ...Array.from({ length: Math.min(16, Math.max(0, ...monitorHistory.map((sample) => sample.storageVolumeCount))) }, (_, rank) => {
        const volume = point.storageVolumes[rank];
        return [volume?.totalBytes ?? null, volume?.usedBytes ?? null, volume?.availableBytes ?? null, volume?.usedPercent ?? null, volume?.status ?? null];
      }).flat(),
      point.battery,
      point.batteryState,
      point.cpuState,
      point.processMemoryState,
      point.gpuState,
      point.gpuAdapterCount,
      point.networkInterfaceCount,
      point.networkState,
      point.systemDiskCount,
      point.systemDiskState,
      point.processDiskIoState,
      point.processResidentBytes,
      point.processVirtualBytes,
      point.processRead,
      point.processWrite,
      point.download,
      point.upload,
      point.diskRead,
      point.diskWrite,
      ...gpuLabels.flatMap((label) => [point.gpu[label] ?? null, point.gpuMemory[label] ?? null]),
      ];
    });
    const csv = [columns, ...rows].map((row) => row.map(cell).join(",")).join("\r\n") + "\r\n";
    const url = URL.createObjectURL(new Blob(["\uFEFF", csv], { type: "text/csv;charset=utf-8" }));
    const anchor = document.createElement("a");
    anchor.href = url;
    anchor.download = "midsunday-system-monitor-" + new Date().toISOString().replace(/[:.]/g, "-") + ".csv";
    document.body.appendChild(anchor);
    anchor.click();
    anchor.remove();
    window.setTimeout(() => URL.revokeObjectURL(url), 1000);
    setMonitorExportNotice("CSV exported locally. It contains only the samples currently retained in this session.");
  }

  function buildMonitorHistorySummary(label: string, values: (number | null)[], formatter: (value: number) => string) {
    const valid = values.filter((value): value is number => value !== null && Number.isFinite(value));
    const latest = values.length > 0 ? values[values.length - 1] : null;
    return {
      label,
      latest: latest === null ? "Unavailable" : formatter(latest),
      average: valid.length > 0 ? formatter(valid.reduce((sum, value) => sum + value, 0) / valid.length) : "Unavailable",
      peak: valid.length > 0 ? formatter(Math.max(...valid)) : "Unavailable",
      samples: valid.length + " / " + values.length,
    };
  }

  function monitorStatusLabel(status: string) {
    const labels: Record<string, string> = {
      detected: "Available", partial: "Partially available", warming_up: "Warming up",
      unavailable: "Unavailable", unsupported_platform: "Not supported on this OS",
      unsupported_driver: "Driver not supported", no_adapters: "No adapter detected",
      no_disks: "No disks detected", no_volumes: "No volumes detected",
      no_battery: "No battery detected", software_only: "Software adapter only",
    };
    return labels[status] ?? status.split("_").join(" ");
  }

  function monitorStatusTone(status: string) {
    if (status === "detected") return "available";
    if (status === "partial" || status === "warming_up") return "limited";
    return "unavailable";
  }

  async function refreshHardwareSnapshot() {
    setHardwareBusy(true);
    setHardwareError("");
    try {
      const snapshot = await invoke<HardwareSnapshot>("get_hardware_snapshot");
      setHardwareSnapshot(snapshot);
    } catch (error) {
      setHardwareError("Hardware information is unavailable: " + String(error));
    } finally {
      setHardwareBusy(false);
    }
  }

  async function refreshRuntimeProcessMemory() {
    setRuntimeMemoryBusy(true);
    try {
      const snapshot = await invoke<RuntimeProcessMemorySnapshot>("get_runtime_process_memory");
      setRuntimeProcessMemory(snapshot);
      setRuntimeMemoryCheckedAt(Date.now());
    } catch (error) {
      setRuntimeProcessMemory({ status: "unavailable", residentBytes: null, virtualBytes: null });
      setRuntimeError("Could not inspect inference process memory: " + String(error));
    } finally {
      setRuntimeMemoryBusy(false);
    }
  }

  async function saveEngineSettings() {
    const parsedContext = Number(contextTokens);
    const parsedThreads = cpuThreads.trim() === "" ? null : Number(cpuThreads);
    const parsedMaxTokens = Number(maxTokens);
    const parsedTemperature = Number(temperature);
    const parsedTopP = Number(topP);
    if (!Number.isInteger(parsedContext) || parsedContext < 512 || parsedContext > 32768
      || (parsedThreads !== null && (!Number.isInteger(parsedThreads) || parsedThreads < 1 || parsedThreads > 256))
      || !Number.isInteger(parsedMaxTokens) || parsedMaxTokens < 16 || parsedMaxTokens > 4096
      || !Number.isFinite(parsedTemperature) || parsedTemperature < 0 || parsedTemperature > 2
      || !Number.isFinite(parsedTopP) || parsedTopP <= 0 || parsedTopP > 1) {
      setEngineSettingsNotice("Check the context, CPU thread, and response generation values before saving.");
      return;
    }
    try {
      const saved = await invoke<EngineSettings>("save_engine_settings", { value: {
        executablePath: executablePath.trim(),
        modelPath: modelPath.trim(),
        contextTokens: parsedContext,
        cpuThreads: parsedThreads,
        maxTokens: parsedMaxTokens,
        temperature: parsedTemperature,
        topP: parsedTopP,
      } });
      setEngineSettingsNotice("Local AI and response settings saved on this device.");
      setExecutablePath(saved.executablePath);
    } catch (error) {
      setEngineSettingsNotice("Could not save local AI settings: " + String(error));
    }
  }

  async function startLocalRuntime() {
    if (benchmarkBusy) return;
    if (!executablePath.trim() || !modelPath.trim()) {
      setRuntimeError("Enter both the llama-server executable path and the GGUF model path.");
      return;
    }
    const parsedContext = Number(contextTokens);
    const parsedThreads = cpuThreads.trim() === "" ? null : Number(cpuThreads);
    const parsedMaxTokens = Number(maxTokens);
    const parsedTemperature = Number(temperature);
    const parsedTopP = Number(topP);
    if (!Number.isInteger(parsedContext) || parsedContext < 512 || parsedContext > 32768) {
      setRuntimeError("Context length must be a whole number from 512 to 32,768.");
      return;
    }
    if (parsedThreads !== null && (!Number.isInteger(parsedThreads) || parsedThreads < 1 || parsedThreads > 256)) {
      setRuntimeError("CPU threads must be a whole number from 1 to 256, or left blank for automatic.");
      return;
    }
    if (!Number.isInteger(parsedMaxTokens) || parsedMaxTokens < 16 || parsedMaxTokens > 4096
      || !Number.isFinite(parsedTemperature) || parsedTemperature < 0 || parsedTemperature > 2
      || !Number.isFinite(parsedTopP) || parsedTopP <= 0 || parsedTopP > 1) {
      setRuntimeError("Check response settings: maximum tokens 16–4,096, temperature 0–2, and top-p greater than 0 up to 1.");
      return;
    }
    setRuntimeBusy(true);
    setRuntimeError("");
    try {
      const snapshot = await invoke<RuntimeStatusSnapshot>("start_local_runtime", {
        executablePath: executablePath.trim(),
        modelPath: modelPath.trim(),
        host: "127.0.0.1",
        port: 9931,
        contextTokens: parsedContext,
        cpuThreads: parsedThreads,
        maxTokens: parsedMaxTokens,
        temperature: parsedTemperature,
        topP: parsedTopP,
      });
      setRuntimeStatus(snapshot);
      setRuntimeProcessMemory(null);
      setRuntimeMemoryCheckedAt(null);
      setGenerationMemoryReport(null);
      setGenerationMemoryReport(null);
    } catch (error) {
      setRuntimeError(String(error));
      const snapshot = await invoke<RuntimeStatusSnapshot>("get_runtime_status").catch(() => null);
      if (snapshot) setRuntimeStatus(snapshot);
    } finally {
      setRuntimeBusy(false);
    }
  }

  async function stopLocalRuntime() {
    if (benchmarkBusy) return;
    setRuntimeBusy(true);
    setRuntimeError("");
    try {
      const snapshot = await invoke<RuntimeStatusSnapshot>("stop_local_runtime");
      setRuntimeStatus(snapshot);
      setRuntimeProcessMemory(null);
      setRuntimeMemoryCheckedAt(null);
    } catch (error) {
      setRuntimeError(String(error));
    } finally {
      setRuntimeBusy(false);
    }
  }

  function renderSelectedBenchmarkComparison(entry: BenchmarkHistoryEntry) {
    const baselineId = benchmarkComparisonSelection[entry.id];
    const baseline = benchmarkHistory.find(item => item.id === baselineId);
    if (!baseline) return null;
    const sameModel = entry.modelSha256 === baseline.modelSha256;
    const comparison = sameModel
      ? compareBenchmarkReports(entry, baseline)
      : compareBenchmarkModelReports(entry, baseline);
    if (!comparison.comparable) {
      return <div className="settings-footnote"><strong>{sameModel ? "Same-model" : "Cross-model"} comparison unavailable</strong><p>{comparison.reason}</p></div>;
    }
    const overview = sameModel ? null : summarizeBenchmarkComparison(comparison.cases);
    const overviewLabel = (value: { currentBetter: number; baselineBetter: number; ties: number; compared: number }) =>
      value.compared
        ? "This model: " + value.currentBetter + " · Other model: " + value.baselineBetter + " · Ties: " + value.ties + " · Compared: " + value.compared
        : "Insufficient matching metric samples";
    return <div className="settings-footnote">
      <strong>{sameModel ? "Same-model comparison" : "Cross-model comparison"}</strong>
      <p>Compared with {new Date(baseline.startedAtUnixSeconds * 1000).toLocaleString()} · model {baseline.modelSha256?.slice(0, 16)}…</p>
      {overview && <div className="benchmark-comparison-overview">
        <strong>Per-metric comparison overview</strong>
        <p>Generation time (lower is faster): {overviewLabel(overview.generationDuration)}</p>
        <p>First-content latency (lower is faster): {overviewLabel(overview.firstContentLatency)}</p>
        <p>End-to-end output rate (higher is faster): {overviewLabel(overview.outputRate)}</p>
        <p>Peak sampled resident memory (lower is less memory observed): {overviewLabel(overview.peakResidentMemory)}</p>
        <p>Peak sampled virtual memory (lower is less memory observed): {overviewLabel(overview.peakVirtualMemory)}</p>
        <small>These are separate metric counts, not a combined score or overall model ranking.</small>
      </div>}
      {comparison.cases.map(item => <div key={item.caseId}>
        <strong>{item.caseId.replace(/-/g, " ")}</strong>
        <p>Generation: {formatBenchmarkComparisonMetric(item.generationDuration, "ms")}</p>
        {renderBenchmarkRangeVisual(item.generationDuration, "Generation time", "ms")}
        <p>First-content: {item.firstContentLatency ? formatBenchmarkComparisonMetric(item.firstContentLatency, "ms") : "Unavailable in one or both reports"}</p>
        {item.firstContentLatency && renderBenchmarkRangeVisual(item.firstContentLatency, "First-content latency", "ms")}
        <p>End-to-end output rate: {item.outputRate ? formatBenchmarkComparisonMetric(item.outputRate, "tokens/s", 1000) : "Unavailable in one or both reports"}</p>
        {item.outputRate && renderBenchmarkRangeVisual(item.outputRate, "End-to-end output rate", "tokens/s", 1000)}
        <p>Peak sampled resident memory: {item.peakResidentBytes !== null ? formatBenchmarkMemoryComparison(item.peakResidentBytes) : "Unavailable in one or both reports"}</p>
        <p>Peak sampled virtual memory: {item.peakVirtualBytes !== null ? formatBenchmarkMemoryComparison(item.peakVirtualBytes) : "Unavailable in one or both reports"}</p>
      </div>)}
      <p>Performance observations only—not answer-quality scoring, model-fit certification, or a guarantee for other machines.</p>
    </div>;
  }

  function applyLocalBenchmarkHistory(entries: BenchmarkHistoryEntry[]) {
    setBenchmarkHistory(entries);
    setBenchmarkComparisonSelection(current => reconcileBenchmarkComparisonSelections(entries, current));
  }
  async function refreshLocalBenchmarkHistory() {
    setBenchmarkHistoryBusy(true); setBenchmarkHistoryError("");
    try { applyLocalBenchmarkHistory(await invoke<BenchmarkHistoryEntry[]>("get_local_benchmark_history")); }
    catch(error) { setBenchmarkHistoryError(String(error)); }
    finally { setBenchmarkHistoryBusy(false); }
  }
  async function deleteLocalBenchmarkHistory(id:number) {
    try { await invoke<boolean>("delete_local_benchmark_report",{id}); await refreshLocalBenchmarkHistory(); }
    catch(error) { setBenchmarkHistoryError(String(error)); }
  }
  async function exportLocalBenchmarkHistory() {
    if (!benchmarkHistory.length || benchmarkHistoryBusy) return;
    setBenchmarkHistoryBusy(true); setBenchmarkHistoryError(""); setBenchmarkHistoryStatus("");
    try {
      const selected = await save({
        title: "Export local benchmark history",
        defaultPath: "midSunday-benchmark-history.json",
        filters: [{ name: "JSON benchmark history", extensions: ["json"] }],
      });
      if (!selected) return;
      const count = await invoke<number>("export_local_benchmark_history", { filePath: selected });
      setBenchmarkHistoryStatus(`Exported ${count} aggregate benchmark report(s) to the selected file. The export contains no prompts, answers, raw samples, conversations, memories, or model paths.`);
    } catch (error) {
      setBenchmarkHistoryError(typeof error === "string" ? error : "Benchmark history could not be exported to the selected location.");
    } finally {
      setBenchmarkHistoryBusy(false);
    }
  }
  async function importLocalBenchmarkHistory() {
    if (benchmarkHistoryBusy) return;
    setBenchmarkHistoryBusy(true); setBenchmarkHistoryError(""); setBenchmarkHistoryStatus("");
    try {
      const selected = await open({
        title: "Import local benchmark history",
        multiple: false,
        directory: false,
        filters: [{ name: "JSON benchmark history", extensions: ["json"] }],
      });
      if (!selected || Array.isArray(selected)) return;
      const count = await invoke<number>("import_local_benchmark_history", { filePath: selected });
      await refreshLocalBenchmarkHistory();
      setBenchmarkHistoryStatus(count
        ? `Imported ${count} aggregate benchmark report(s). Existing duplicates were skipped and history remains limited to 30 reports.`
        : "No new reports were imported. The selected file may contain only reports already saved on this device.");
    } catch (error) {
      setBenchmarkHistoryError(typeof error === "string" ? error : "Benchmark history could not be imported from the selected file.");
    } finally {
      setBenchmarkHistoryBusy(false);
    }
  }
  async function clearLocalBenchmarkHistory() {
    if(!benchmarkHistory.length || !window.confirm("Delete all saved benchmark reports from this device?")) return;
    try { await invoke<number>("clear_local_benchmark_history"); applyLocalBenchmarkHistory([]); setBenchmarkHistoryError(""); }
    catch(error) { setBenchmarkHistoryError(String(error)); }
  }
  async function runLocalBenchmark() {
    if (benchmarkBusy || isGenerating || runtimeBusy || runtimeStatus.status !== "ready") return;
    setBenchmarkBusy(true);
    setBenchmarkError("");
    setBenchmarkReport(null);
    setBenchmarkProgress({
      status: "starting", caseId: null, category: null, currentRun: 0,
      totalRuns: 24, completedRuns: 0, isWarmup: false,
      message: "Preparing the fixed local benchmark suite…",
    });
    const channel = new Channel<BenchmarkProgress>();
    channel.onmessage = (progress) => setBenchmarkProgress(progress);
    try {
      const report = await invoke<BenchmarkRunReport>("run_local_benchmark", {
        options: { warmupRunsPerCase: 1, measuredRunsPerCase: 3 },
        onProgress: channel,
      });
      setBenchmarkReport(report);
      if(report.summaries.length){try{await invoke<BenchmarkHistoryEntry>("save_local_benchmark_report",{report});await refreshLocalBenchmarkHistory();}catch(error){setBenchmarkHistoryError("Benchmark finished, but history could not be saved: "+String(error));}}
      // The native progress channel already delivered the authoritative final
      // status/message, including a failed run's partial-result explanation.
    } catch (error) {
      setBenchmarkError(String(error));
      setBenchmarkProgress((current) => current ? {
        ...current, status: "failed", message: "The benchmark stopped before a report could be returned.",
      } : current);
    } finally {
      setBenchmarkBusy(false);
      const snapshot = await invoke<RuntimeStatusSnapshot>("get_runtime_status").catch(() => null);
      if (snapshot) setRuntimeStatus(snapshot);
    }
  }

  async function cancelLocalBenchmark() {
    try {
      const cancelled = await invoke<boolean>("cancel_local_benchmark");
      if (!cancelled) setBenchmarkError("There is no active benchmark to cancel.");
    } catch (error) {
      setBenchmarkError("Could not cancel the benchmark: " + String(error));
    }
  }

  function formatBenchmarkChange(change: number | null, higherIsBetter: boolean) {
    if (change === null || !Number.isFinite(change)) return "percentage unavailable (zero baseline)";
    const direction = Math.abs(change) < 0.05 ? "unchanged" : ((change > 0) === higherIsBetter ? "improved" : "regressed");
    return `${change > 0 ? "+" : ""}${change.toFixed(1)}% (${direction})`;
  }

  function formatBenchmarkMetric(metric: BenchmarkMetricSummary | null, unit: string, divisor = 1) {
    if (!metric) return "Unavailable";
    const digits = divisor === 1000 ? 2 : divisor === 1 ? 0 : 1;
    const value = (amount: number) => (amount / divisor).toFixed(digits) + " " + unit;
    return value(metric.median) + " median · " + value(metric.minimum) + "–" + value(metric.maximum) + " · " + metric.sampleCount + " samples";
  }

  function formatBenchmarkComparisonMetric(metric:{baseline:number;current:number;changePercent:number|null;baselineRange:{minimum:number;maximum:number;sampleCount:number}|null;currentRange:{minimum:number;maximum:number;sampleCount:number}|null},unit:string,divisor=1) {
    const digits=divisor===1000?2:0;
    const value=(amount:number)=>(amount/divisor).toFixed(digits)+" "+unit;
    const range=(item:typeof metric.baselineRange)=>item?" · observed range "+value(item.minimum)+"–"+value(item.maximum)+" · "+item.sampleCount+" samples":"";
    return "Baseline "+value(metric.baseline)+range(metric.baselineRange)+" · current "+value(metric.current)+range(metric.currentRange)+" · "+formatBenchmarkChange(metric.changePercent,unit==="tokens/s");
  }


  function renderBenchmarkRangeVisual(metric: { baseline:number; current:number; baselineRange:{minimum:number;maximum:number;sampleCount:number}|null; currentRange:{minimum:number;maximum:number;sampleCount:number}|null }, label:string, unit:string, divisor=1) {
    const visual = getBenchmarkComparisonRange(metric);
    if (!visual) return null;
    const digits = divisor === 1000 ? 2 : 0;
    const formatAxis = (amount:number) => (amount/divisor).toFixed(digits)+" "+unit;
    const row = (name: string, value: typeof visual.baseline) => <div className="benchmark-range-row"><span>{name}</span><div className="benchmark-range-track" role="img" aria-label={label+" "+name.toLowerCase()+" observed minimum "+value.minimum+", median "+value.median+", maximum "+value.maximum+", from "+value.sampleCount+" samples"}><span className="benchmark-range-band" style={{left: value.startPercent+"%", width: Math.max(value.endPercent-value.startPercent, 0.8)+"%"}}/><span className="benchmark-range-median" style={{left: value.medianPercent+"%"}}/></div></div>;
    return <div className="benchmark-range-visual" role="group" aria-label={label+" observed range comparison"}>
      <div className="benchmark-range-legend"><span><i className="benchmark-range-legend-band"/>Observed min–max</span><span><i className="benchmark-range-legend-median"/>Median</span></div>
      {row("Baseline",visual.baseline)}{row("Current",visual.current)}
      <div className="benchmark-range-axis" aria-label={"Shared scale from "+formatAxis(visual.scaleMinimum)+" to "+formatAxis(visual.scaleMaximum)}><span>{formatAxis(visual.scaleMinimum)}</span><span>{formatAxis(visual.scaleMaximum)}</span></div>
    </div>;
  }

  function formatBenchmarkMemoryComparison(metric:{baseline:number;current:number;changePercent:number|null}) {
    return "Baseline "+formatModelSize(metric.baseline)+" · current "+formatModelSize(metric.current)+" · "+formatBenchmarkChange(metric.changePercent,false);
  }

  async function cancelGeneration() {
    try {
      await invoke<boolean>("cancel_local_generation");
    } catch (error) {
      setRuntimeError(String(error));
    }
  }

  function addFilePreviewToDraft(path: string, content: string): boolean {
    if (isGenerating) {
      setRuntimeError("Stop the current response before adding a file excerpt to the message draft.");
      return false;
    }
    const result = appendFilePreviewToDraft(draft, path, content, MAX_PROMPT_BYTES);
    if (!result) {
      setRuntimeError("There is not enough room in the 32 KB message limit for this file excerpt. Shorten your existing draft and try again.");
      return false;
    }
    setDraft(result.draft);
    setSection("chat");
    setRuntimeError("");
    setContextUsageNotice(
      "A user-approved file excerpt was added to your draft" +
      (result.truncated ? " (shortened to fit the 32 KB message limit)." : ".") +
      " Review the complete message before pressing Send. Sending saves it in this local conversation."
    );
    return true;
  }

  function handleComposerKey(event: KeyboardEvent<HTMLTextAreaElement>) {
    if (event.key === "Enter" && !event.shiftKey) {
      event.preventDefault();
      event.currentTarget.form?.requestSubmit();
    }
  }

  async function toggleLaunchAtLogin() {
    if (launchAtLoginBusy) return;
    const requested = !launchAtLogin;
    setLaunchAtLoginBusy(true);
    setLaunchAtLoginError("");
    try {
      if (requested) await enableAutostart();
      else await disableAutostart();
      const confirmed = await isAutostartEnabled();
      setLaunchAtLogin(confirmed);
      if (confirmed !== requested) setLaunchAtLoginError("The operating system did not confirm the requested startup setting.");
    } catch {
      setLaunchAtLoginError("Could not change the operating-system startup setting. Check your account permissions and try again.");
      try { setLaunchAtLogin(await isAutostartEnabled()); } catch { /* Keep the last confirmed state. */ }
    } finally {
      setLaunchAtLoginBusy(false);
    }
  }

  const statusLabel = backendState === "connected" ? "Core connected" : backendState === "checking" ? "Checking core" : "Core unavailable";

  const monitorCaptureIntervals = monitorHistory.slice(1).map((point, index) => point.capturedAtUnixMillis - monitorHistory[index].capturedAtUnixMillis).filter((elapsedMs) => Number.isFinite(elapsedMs) && elapsedMs > 0);
  const sortedMonitorCaptureIntervals = [...monitorCaptureIntervals].sort((left, right) => left - right);
  const middleMonitorInterval = Math.floor(sortedMonitorCaptureIntervals.length / 2);
  const medianMonitorIntervalMs = sortedMonitorCaptureIntervals.length === 0 ? null : sortedMonitorCaptureIntervals.length % 2 === 0
    ? (sortedMonitorCaptureIntervals[middleMonitorInterval - 1] + sortedMonitorCaptureIntervals[middleMonitorInterval]) / 2
    : sortedMonitorCaptureIntervals[middleMonitorInterval];
  const sortedMonitorIntervalDeviations = medianMonitorIntervalMs === null ? [] : monitorCaptureIntervals
    .map((elapsedMs) => Math.abs(elapsedMs - medianMonitorIntervalMs))
    .sort((left, right) => left - right);
  const middleMonitorDeviation = Math.floor(sortedMonitorIntervalDeviations.length / 2);
  const monitorCaptureTiming = {
    intervalCount: monitorCaptureIntervals.length,
    fastestIntervalMs: sortedMonitorCaptureIntervals.length > 0 ? sortedMonitorCaptureIntervals[0] : null,
    medianIntervalMs: medianMonitorIntervalMs,
    medianAbsoluteDeviationMs: sortedMonitorIntervalDeviations.length === 0 ? null : sortedMonitorIntervalDeviations.length % 2 === 0
      ? (sortedMonitorIntervalDeviations[middleMonitorDeviation - 1] + sortedMonitorIntervalDeviations[middleMonitorDeviation]) / 2
      : sortedMonitorIntervalDeviations[middleMonitorDeviation],
    averageIntervalMs: monitorCaptureIntervals.length > 0 ? monitorCaptureIntervals.reduce((total, elapsedMs) => total + elapsedMs, 0) / monitorCaptureIntervals.length : null,
    longestGapMs: monitorCaptureIntervals.length > 0 ? Math.max(...monitorCaptureIntervals) : null,
    delayedIntervals: monitorCaptureIntervals.filter((elapsedMs) => elapsedMs > 2250).length,
  };
  const formatMonitorDuration = (elapsedMs: number | null) => elapsedMs === null ? "Unavailable" : elapsedMs >= 10000 ? (elapsedMs / 1000).toFixed(1) + " s" : (elapsedMs / 1000).toFixed(2) + " s";

  const cpuStateCounts = monitorHistory.reduce<Record<string, number>>((counts, point) => {
    counts[point.cpuState] = (counts[point.cpuState] ?? 0) + 1;
    return counts;
  }, {});
  const cpuStateSummary = ["detected", "warming_up", "unavailable"].filter((state) => (cpuStateCounts[state] ?? 0) > 0).map((state) => state.replace("_", " ") + ": " + cpuStateCounts[state]).join(" · ");
  const processMemoryStateCounts = monitorHistory.reduce<Record<string, number>>((counts, point) => {
    counts[point.processMemoryState] = (counts[point.processMemoryState] ?? 0) + 1;
    return counts;
  }, {});
  const processMemoryStateSummary = ["detected", "unavailable"].filter((state) => (processMemoryStateCounts[state] ?? 0) > 0).map((state) => state.replace("_", " ") + ": " + processMemoryStateCounts[state]).join(" · ");
  const gpuStateCounts = monitorHistory.reduce<Record<string, number>>((counts, point) => {
    counts[point.gpuState] = (counts[point.gpuState] ?? 0) + 1;
    return counts;
  }, {});
  const gpuStateSummary = ["detected", "partial", "software_only", "warming_up", "no_adapters", "unsupported_platform", "unsupported_driver", "unavailable"]
    .filter((state) => (gpuStateCounts[state] ?? 0) > 0)
    .map((state) => state.replace("_", " ") + ": " + gpuStateCounts[state])
    .join(" · ");

  const batteryStateCounts = monitorHistory.reduce<Record<string, number>>((counts, point) => {
    counts[point.batteryState] = (counts[point.batteryState] ?? 0) + 1;
    return counts;
  }, {});
  const batteryStateSummary = ["charging", "discharging", "full", "empty", "paused", "mixed", "unknown", "not_present", "unavailable"]
    .filter((state) => (batteryStateCounts[state] ?? 0) > 0)
    .map((state) => state.replace("_", " ") + ": " + batteryStateCounts[state])
    .join(" · ");

  const networkStateCounts = monitorHistory.reduce<Record<string, number>>((counts, point) => {
    counts[point.networkState] = (counts[point.networkState] ?? 0) + 1;
    return counts;
  }, {});
  const networkStateSummary = ["detected", "warming_up", "unavailable"]
    .filter((state) => (networkStateCounts[state] ?? 0) > 0)
    .map((state) => state.replace("_", " ") + ": " + networkStateCounts[state])
    .join(" · ");

  const systemDiskStateCounts = monitorHistory.reduce<Record<string, number>>((counts, point) => {
    counts[point.systemDiskState] = (counts[point.systemDiskState] ?? 0) + 1;
    return counts;
  }, {});
  const systemDiskStateSummary = ["detected", "warming_up", "no_disks", "unavailable"]
    .filter((state) => (systemDiskStateCounts[state] ?? 0) > 0)
    .map((state) => state.replace("_", " ") + ": " + systemDiskStateCounts[state])
    .join(" · ");
  const processDiskIoStateCounts = monitorHistory.reduce<Record<string, number>>((counts, point) => {
    counts[point.processDiskIoState] = (counts[point.processDiskIoState] ?? 0) + 1;
    return counts;
  }, {});
  const processDiskIoStateSummary = ["detected", "warming_up", "unavailable"]
    .filter((state) => (processDiskIoStateCounts[state] ?? 0) > 0)
    .map((state) => state.replace("_", " ") + ": " + processDiskIoStateCounts[state])
    .join(" · ");

  const monitorHistorySummaryRows = [
    buildMonitorHistorySummary("CPU utilisation", monitorHistory.map((point) => point.cpu), (value) => value.toFixed(1) + "%"),
    ...Array.from({ length: monitorHistory[monitorHistory.length - 1]?.coreCount ?? 0 }, (_, index) => {
      const currentCoreCount = monitorHistory[monitorHistory.length - 1]?.coreCount ?? 0;
      return buildMonitorHistorySummary(
        "Logical processor " + (index + 1),
        monitorHistory.map((point) => point.coreCount === currentCoreCount ? (point.cores[index] ?? null) : null),
        (value) => value.toFixed(1) + "%",
      );
    }),
    buildMonitorHistorySummary("System RAM", monitorHistory.map((point) => point.ram), (value) => value.toFixed(1) + "%"),
    buildMonitorHistorySummary("System RAM used", monitorHistory.map((point) => point.systemUsedMemoryBytes), (value) => formatModelSize(value)),
    buildMonitorHistorySummary("System RAM available", monitorHistory.map((point) => point.systemAvailableMemoryBytes), (value) => formatModelSize(value)),
    buildMonitorHistorySummary("System RAM total capacity", monitorHistory.map((point) => point.systemTotalMemoryBytes), (value) => formatModelSize(value)),
    buildMonitorHistorySummary("Reported system disk count", monitorHistory.map((point) => point.systemDiskCount), (value) => String(Math.round(value))),
    ...Array.from({ length: Math.min(16, monitorHistory[monitorHistory.length - 1]?.storageVolumeCount ?? 0) }, (_, index) => {
      const count = monitorHistory[monitorHistory.length - 1]?.storageVolumeCount ?? 0;
      const rank = index === 0 ? "Largest" : index === 1 ? "2nd-largest" : index === 2 ? "3rd-largest" : `${index + 1}th-largest`;
      const matching = monitorHistory.map((point) => point.storageVolumeCount === count ? point.storageVolumes[index] : null);
      return [
        buildMonitorHistorySummary(rank + " volume used", matching.map((volume) => volume?.usedBytes ?? null), (value) => formatModelSize(value)),
        buildMonitorHistorySummary(rank + " volume free", matching.map((volume) => volume?.availableBytes ?? null), (value) => formatModelSize(value)),
        buildMonitorHistorySummary(rank + " volume capacity", matching.map((volume) => volume?.totalBytes ?? null), (value) => formatModelSize(value)),
      ];
    }).flat(),
    buildMonitorHistorySummary("Battery charge", monitorHistory.map((point) => point.battery), (value) => value.toFixed(1) + "%"),
    buildMonitorHistorySummary("Reported GPU adapter count", monitorHistory.map((point) => point.gpuAdapterCount), (value) => String(Math.round(value))),
    buildMonitorHistorySummary("Network interface count", monitorHistory.map((point) => point.networkInterfaceCount), (value) => String(Math.round(value))),
    buildMonitorHistorySummary("midSunday resident memory", monitorHistory.map((point) => point.processResidentBytes), (value) => formatModelSize(value)),
    buildMonitorHistorySummary("midSunday virtual address space", monitorHistory.map((point) => point.processVirtualBytes), (value) => formatModelSize(value)),
    buildMonitorHistorySummary("midSunday process disk read", monitorHistory.map((point) => point.processRead), (value) => formatTransferRate(value)),
    buildMonitorHistorySummary("midSunday process disk write", monitorHistory.map((point) => point.processWrite), (value) => formatTransferRate(value)),
    buildMonitorHistorySummary("Network download", monitorHistory.map((point) => point.download), (value) => formatTransferRate(value)),
    buildMonitorHistorySummary("Network upload", monitorHistory.map((point) => point.upload), (value) => formatTransferRate(value)),
    buildMonitorHistorySummary("Disk read", monitorHistory.map((point) => point.diskRead), (value) => formatTransferRate(value)),
    buildMonitorHistorySummary("Disk write", monitorHistory.map((point) => point.diskWrite), (value) => formatTransferRate(value)),
    ...(liveMetrics?.gpu.adapters.flatMap((gpu) => [
      buildMonitorHistorySummary(gpu.label + " GPU", monitorHistory.map((point) => point.gpu[gpu.label] ?? null), (value) => value.toFixed(1) + "%"),
      buildMonitorHistorySummary(gpu.label + (gpu.memoryKind === "metal_working_set" ? " working set" : gpu.source.includes("NVIDIA NVML") ? " framebuffer" : " GPU memory"), monitorHistory.map((point) => point.gpuMemory[gpu.label] ?? null), (value) => value.toFixed(1) + "%"),
    ]) ?? []),
  ];

  const visibleConversations = conversations
    .filter((conversation) => conversationOrganization.archived.includes(conversation.id) === showArchivedConversations)
    .sort((left, right) => Number(conversationOrganization.pinned.includes(right.id)) - Number(conversationOrganization.pinned.includes(left.id)) || right.updatedAt - left.updatedAt);

  const showFirstLaunchGreeting = companionLoadSucceeded && conversationHistoryLoaded && !hasConversationHistory && !companionSettings.firstLaunchGreetingShown;
  const effectiveGreetingLanguage = resolveReplyLanguagePreference(companionSettings.replyLanguagePreference, companionSettings.regionPreference, navigator.language, Intl.DateTimeFormat().resolvedOptions().timeZone);
  const welcomeGreeting = buildLocalGreeting(companionSettings.companionNickname, personality, userProfile.preferredName, userProfile.useName, new Date(), navigator.language, companionSettings.greetingTemplates ?? [], showFirstLaunchGreeting, effectiveGreetingLanguage);

  return (
    <main className="workspace">
      <AsyncApplicationErrorMonitor />
      <NativePanicRecoveryNotice />
      <StartupHealthCheckNotice />
      <aside className="sidebar">
        <div className="brand-row">
          <div className="brand-mark">m</div>
          <div className="brand-copy"><strong>midSunday</strong><span>AI PERSONAL COMPANION</span></div>
        </div>

        <button className="new-chat-button" onClick={startNewChat}><span>＋</span> New conversation</button>

        <div className="side-label">WORKSPACE</div>
        <nav className="main-nav" aria-label="Main navigation">
          <button className={section === "chat" ? "nav-item active" : "nav-item"} onClick={() => setSection("chat")}><span className="nav-icon">◷</span> Conversations</button>
          <button className={section === "characters" ? "nav-item active" : "nav-item"} onClick={() => setSection("characters")}><span className="nav-icon">✧</span> Companions</button>
          <button className={section === "settings" ? "nav-item active" : "nav-item"} onClick={() => setSection("settings")}><span className="nav-icon">⚙</span> Settings</button>
        </nav>

        <div className="side-label recent-label">{showArchivedConversations ? "ARCHIVED" : "RECENT"}</div>
        <button className="conversation-action" style={{ width: "100%", marginBottom: 8 }} onClick={() => setShowArchivedConversations((value) => !value)}>{showArchivedConversations ? "← Back to recent" : "▤ View archived conversations"}</button>
        <div className="conversation-list">{visibleConversations.slice(0, 30).map((conversation) => <div className="conversation-list-row" key={conversation.id}><button className={activeConversationId === conversation.id ? "recent-chat selected" : "recent-chat"} onClick={() => void openConversation(conversation)}><span className="recent-dot" />{conversationOrganization.pinned.includes(conversation.id) ? "★ " : ""}{conversation.title}</button><button className="conversation-action" title="Pin or unpin conversation" aria-label="Pin or unpin conversation" onClick={() => toggleConversationPinned(conversation.id)}>{conversationOrganization.pinned.includes(conversation.id) ? "★" : "☆"}</button><button className="conversation-action" title="Archive or restore conversation" aria-label="Archive or restore conversation" onClick={() => toggleConversationArchived(conversation.id)}>{showArchivedConversations ? "↩" : "▤"}</button><button className="conversation-action" title="Rename conversation" aria-label="Rename conversation" onClick={() => void renameConversation(conversation)}>✎</button><button className="conversation-action delete" title="Delete conversation" aria-label="Delete conversation" onClick={() => void deleteConversation(conversation)}>×</button></div>)}</div>

        <div className="sidebar-bottom">
          <div className="privacy-mini"><span className="privacy-icon">⌑</span><div><strong>Private by design</strong><span>Your space stays yours.</span></div></div>
          <div className="profile-row"><div className="profile-avatar">m</div><div className="profile-copy"><strong>Local workspace</strong><span>No account connected</span></div><span className="more-mark">···</span></div>
        </div>
      </aside>

      <section className="main-panel">
        <header className="topbar">
          <div className="breadcrumb"><span>Workspace</span><b>/</b><strong>{section === "chat" ? "Conversations" : section === "characters" ? "Companions" : "Settings"}</strong></div>
          <div className="topbar-right"><span className="offline-pill"><i /> Local-first</span><span className="version-label">0.1.0 · Prototype</span></div>
        </header>

        {section === "chat" && (
          <div className="chat-layout">
            <div className="chat-heading">
              <div><p className="eyebrow">YOUR PERSONAL SPACE</p><h1>{messages.length ? conversationName : "Good to have you here."}</h1><p className="heading-subtitle">A little space to think, plan, and talk things through.</p></div>
              <button className="icon-button" title="Start a new conversation" onClick={startNewChat}>＋</button>
            </div>

                  <section className="voice-home-panel" aria-labelledby="voice-home-title">
                    <div className="voice-home-heading">
                      <div><span className="eyebrow">VOICE & PRIVACY</span><h3 id="voice-home-title">Choose how you speak</h3><p>Pick the interaction styles that suit you. You can choose one, several, or none.</p></div>
                      <button type="button" role="switch" aria-checked={voicePreferences.microphonePrivacyEnabled} aria-label={voicePreferences.microphonePrivacyEnabled ? "Turn off the master microphone privacy gate" : "Turn on the master microphone privacy gate"} className={voicePreferences.microphonePrivacyEnabled ? "voice-privacy-status enabled" : "voice-privacy-status"} disabled={!nativePrivacyGateReady} onClick={() => void synchronizeNativePrivacyGate(!voicePreferences.microphonePrivacyEnabled, true)}>{voicePreferences.microphonePrivacyEnabled ? "Microphone gate on · Block all" : "Microphone blocked · Enable gate"}</button>
                    </div>
                    <div className="voice-home-controls">
                      <button type="button" role="switch" aria-checked={voicePreferences.awarenessEnabled} disabled={!nativePrivacyGateReady || (!voicePreferences.microphonePrivacyEnabled && !voicePreferences.awarenessEnabled)} className={voicePreferences.awarenessEnabled ? "voice-mode-chip selected" : "voice-mode-chip"} onClick={() => { void updateNativeVoiceMode("awareness", !voicePreferences.awarenessEnabled); }}>
                        <span className="voice-mode-icon">◉</span><strong>Awareness</strong><small>Optional ambient voice awareness</small><span className="voice-mode-state">{voicePreferences.awarenessEnabled ? "Preferred" : "Off"}</span>
                      </button>
                      <button type="button" role="switch" aria-checked={voicePreferences.voiceConversationEnabled} disabled={!nativePrivacyGateReady || (!voicePreferences.microphonePrivacyEnabled && !voicePreferences.voiceConversationEnabled)} className={voicePreferences.voiceConversationEnabled ? "voice-mode-chip selected" : "voice-mode-chip"} onClick={() => { void updateNativeVoiceMode("voiceConversation", !voicePreferences.voiceConversationEnabled); }}>
                        <span className="voice-mode-icon">◖</span><strong>Voice Conversation</strong><small>Hands-free, multi-turn conversation</small><span className="voice-mode-state">{voicePreferences.voiceConversationEnabled ? "Preferred" : "Off"}</span>
                      </button>
                      <button type="button" role="switch" aria-checked={voicePreferences.pushToTalkEnabled} disabled={!nativePrivacyGateReady || (!voicePreferences.microphonePrivacyEnabled && !voicePreferences.pushToTalkEnabled)} className={voicePreferences.pushToTalkEnabled ? "voice-mode-chip selected" : "voice-mode-chip"} onClick={() => { void updateNativeVoiceMode("pushToTalk", !voicePreferences.pushToTalkEnabled); }}>
                        <span className="voice-mode-icon">⌁</span><strong>Push-to-Talk</strong><small>Speak only when you deliberately start</small><span className="voice-mode-state">{voicePreferences.pushToTalkEnabled ? "Preferred" : "Off"}</span>
                      </button>
                    </div>
                    <div className="voice-home-awareness" aria-label="Awareness quick control">
                      <div className="voice-home-awareness-copy" aria-live="polite">
                        <strong>{awarenessCaptureStatus?.status === "listening" ? "MICROPHONE ACTIVE · AWARENESS LISTENING" : awarenessCaptureStatus?.status === "failed" ? "Awareness stopped after an error" : "Awareness is stopped"}</strong>
                        <span>{awarenessCaptureStatus?.status === "listening" ? `Local speech activity: ${awarenessCaptureStatus.speechStarts} detected · ${awarenessCaptureStatus.speechEnds} ended. No transcript or recording is saved.` : "Start a separate local VAD session when you want ambient speech activity detection. It does not transcribe or create memories."}</span>
                      </div>
                      <div className="voice-home-awareness-actions">
                        {awarenessCaptureStatus?.status === "listening"
                          ? <button type="button" className="ptt-stop-button" onClick={() => void stopAwarenessCapture()} disabled={awarenessCaptureBusy}>Stop Awareness</button>
                          : <button type="button" className="primary-action" onClick={() => void startAwarenessCapture()} disabled={awarenessCaptureBusy || !nativePrivacyGateReady || !voicePreferences.microphonePrivacyEnabled || !voicePreferences.awarenessEnabled}>Start Awareness</button>}
                      </div>
                      <p className="voice-home-awareness-feedback" role="status" aria-live="polite">{awarenessCaptureNotice || awarenessCaptureStatus?.message || (!voicePreferences.awarenessEnabled ? "Enable Awareness above before starting a session." : !voicePreferences.microphonePrivacyEnabled ? "The master microphone privacy gate is off." : "Microphone capture begins only after you press Start Awareness.")}</p>
                    </div>
                    <div className="voice-home-session-controls" aria-label="Active microphone sessions">
                      {["listening", "processing", "transcribing"].includes(voiceConversationStatus?.status ?? "") || voiceConversationAutoState !== "idle"
                        ? <div className="voice-home-session-row"><span><strong>Voice Conversation</strong><small>{voiceConversationStatus?.status === "listening" ? "Listening" : voiceConversationStatus?.status === "transcribing" ? "Transcribing locally" : voiceConversationAutoState === "speaking" ? "Speaking reply" : "Processing turn"}</small></span><button type="button" className="ptt-stop-button" onClick={() => void stopVoiceConversation()} disabled={voiceConversationBusy}>Stop Voice Conversation</button></div>
                        : null}
                      {audioCaptureStatus?.status === "listening"
                        ? <div className="voice-home-session-row"><span><strong>Push-to-Talk</strong><small>Microphone active · {((audioCaptureStatus.sampleCount ?? 0) / ((audioCaptureStatus.sampleRateHz ?? 1) * (audioCaptureStatus.channels ?? 1))).toFixed(1)}s captured</small></span><div className="voice-home-session-actions"><button type="button" className="ptt-stop-button" onClick={() => void stopSpeechCapture()} disabled={speechCaptureBusy}>Stop</button><button type="button" className="secondary-action" onClick={() => void cancelSpeechCapture()} disabled={speechCaptureBusy}>Cancel</button></div></div>
                        : null}
                      {awarenessCaptureStatus?.status !== "listening" && !["listening", "processing", "transcribing"].includes(voiceConversationStatus?.status ?? "") && voiceConversationAutoState === "idle" && audioCaptureStatus?.status !== "listening"
                        ? <p className="voice-home-note">No microphone session is currently active.</p>
                        : null}
                    </div>
                    <p className="voice-home-note">{voicePreferences.microphonePrivacyEnabled ? "The master gate permits only individually enabled modes. It does not start capture. Use Block all for an immediate privacy shutdown." : "The master microphone privacy gate is off. All voice modes are blocked; enabling it still will not start a microphone session."}</p>
                    <button type="button" className="voice-settings-shortcut" onClick={() => setSection("settings")}>Manage voice and privacy settings <span aria-hidden="true">→</span></button>
                  </section>

            <div className="conversation-area">
              {messages.length === 0 ? (
                <div className="empty-state">
                  <div className="orb-wrap"><div className="orb"><span>m</span></div><i className="orb-spark spark-one">✦</i><i className="orb-spark spark-two">✧</i></div>
                  <h2>{welcomeGreeting.title}</h2>
                  <p>{welcomeGreeting.subtitle}</p>

                  {runtimeStatus.status !== "ready" && <section className="setup-guide" aria-labelledby="setup-guide-title">
                    <div className="setup-guide-heading"><div><span className="eyebrow">FIRST STEPS</span><h3 id="setup-guide-title">Get your local companion ready</h3><p>midSunday runs models stored on your device. No account, cloud model, or automatic download is required.</p></div><span className="setup-guide-mark" aria-hidden="true">✦</span></div>
                    <div className="setup-guide-steps">
                      <div className={localSetupReadiness?.executable.status === "ready" ? "setup-guide-step complete" : "setup-guide-step"}><span className="setup-guide-number">1</span><div><strong>Choose your local AI server</strong><small>{localSetupReadiness?.executable.detail ?? (executablePath.trim() ? "Path entered. Check the file before starting the engine." : "Select an existing llama.cpp server executable in Settings.")}</small></div><span className="setup-guide-state">{localSetupReadiness ? localSetupReadiness.executable.status.replace(/_/g, " ") : "Not checked"}</span></div>
                      <div className={localSetupReadiness?.model.status === "ready" ? "setup-guide-step complete" : "setup-guide-step"}><span className="setup-guide-number">2</span><div><strong>Select a GGUF model</strong><small>{localSetupReadiness?.model.detail ?? (modelPath.trim() ? "Path entered. Check the GGUF file before starting the engine." : "Choose a GGUF model already stored on this device.")}{localModels.length > 0 ? " " + localModels.length + " model(s) in your catalogue." : ""}</small></div><span className="setup-guide-state">{localSetupReadiness ? localSetupReadiness.model.status.replace(/_/g, " ") : "Not checked"}</span></div>
                      <div className={runtimeStatus.status === "ready" ? "setup-guide-step complete" : "setup-guide-step"}><span className="setup-guide-number">3</span><div><strong>Start your local engine</strong><small>{runtimeStatus.status === "ready" ? "Your local engine is ready for a conversation." : "Start the engine from Local AI engine settings when both paths are configured."}</small></div><span className="setup-guide-state">{runtimeStatus.status === "ready" ? "Ready" : "To do"}</span></div>
                    </div>
                    <div className="setup-guide-actions"><button type="button" className="primary-action" onClick={() => setSection("settings")}>Open local AI settings</button><button type="button" className="secondary-action" onClick={() => void checkLocalSetup()} disabled={localSetupBusy}>{localSetupBusy ? "Checking files…" : "Check setup files"}</button><button type="button" className="secondary-action" onClick={() => setSection("characters")}>Choose a companion</button></div>
                    <p className="setup-guide-note">You can explore themes and companions before connecting a model. A compatible server and model are not bundled with this prototype.</p>
                  </section>}
                  <div className="suggestion-grid">
                    <button onClick={() => setDraft("Help me organise my day")}><span>↗</span><strong>Plan my day</strong><small>Turn a busy day into a clear plan</small></button>
                    <button onClick={() => setDraft("I want to think through an idea")}><span>✧</span><strong>Explore an idea</strong><small>Work through a thought together</small></button>
                    <button onClick={() => setDraft("Help me learn something new")}><span>⌘</span><strong>Learn something</strong><small>Break a topic into simple steps</small></button>
                  </div>
                </div>
              ) : (
                <div className="message-list" aria-live="polite">
                  <div className="date-divider"><span>SAVED ON THIS DEVICE</span></div>
                  {messages.map((message) => (
                    <div className={`message-row ${message.role === "user" ? "user-message" : "assistant-message"}`} key={message.id}>
                      <div className="message-avatar">{message.role === "user" ? "Y" : "m"}</div>
                      <div className="message-content"><div className="message-bubble">{message.text || (isGenerating && message.role === "assistant" ? "Thinking…" : "")}</div><div className="message-actions"><button type="button" className="conversation-action" onClick={() => void copyMessage(message)} disabled={!message.text.trim()}>{copiedMessageId === message.id ? "Copied" : "Copy"}</button><button type="button" className="conversation-action" onClick={() => quoteMessage(message)} disabled={!message.text.trim()}>Use in draft</button>{message.role === "assistant" && <button type="button" className="conversation-action" onClick={() => speechOutputMessageId === message.id && speechOutputStatus.status === "speaking" ? void stopSpeechOutput() : void speakMessage(message)} disabled={!message.text.trim() || speechOutputBusy}>{speechOutputMessageId === message.id && speechOutputStatus.status === "speaking" ? "Stop speaking" : speechOutputBusy && speechOutputMessageId === message.id ? "Starting…" : "Speak"}</button>}</div></div>
                    </div>
                  ))}
                </div>
              )}
            </div>

            <section className="ptt-workspace" aria-labelledby="voice-conversation-title">
              <div className="ptt-notice" role="status"><strong>Speech output:</strong> {speechOutputStatus.detail} <span>Uses an installed operating-system voice locally; no cloud service or voice-model download is used.</span>{speechOutputStatus.status === "speaking" && <button type="button" className="conversation-action" onClick={() => void stopSpeechOutput()} disabled={speechOutputBusy}>Stop playback</button>}</div>
              <div className="ptt-workspace-heading"><div><span className="eyebrow">HANDS-FREE LOCAL VOICE</span><h3 id="voice-conversation-title">Voice Conversation</h3><p>Speak naturally without repeated button presses. Speech is transcribed locally, sent to your selected local AI, and the reply is spoken using an installed system voice before listening resumes. Transcripts are not automatically saved to memory.</p></div><span className={["listening", "processing", "transcribing"].includes(voiceConversationStatus?.status ?? "") ? "ptt-live-indicator active" : voiceConversationStatus?.status === "failed" || voiceConversationStatus?.status === "transcription_failed" ? "ptt-live-indicator failed" : "ptt-live-indicator"}><i />{["listening", "processing", "transcribing"].includes(voiceConversationStatus?.status ?? "") ? "Microphone active" : voiceConversationStatus?.status === "transcribed" ? "Transcript ready" : "Mic idle"}</span></div>
              <div className="ptt-controls">
                <label className="ptt-field"><span>Microphone</span><select value={selectedAudioDeviceId} onChange={(event) => setSelectedAudioDeviceId(event.target.value)} disabled={["listening", "processing", "transcribing"].includes(voiceConversationStatus?.status ?? "") || voiceConversationBusy}><option value="">System default microphone</option>{audioDevices.map((device, index) => <option key={device.deviceId ?? `${device.name}-${index}`} value={device.deviceId ?? ""} disabled={!device.deviceId}>{device.name}{device.isDefault ? " (default)" : ""}</option>)}</select></label>
                <label className="ptt-field"><span>Recognition language</span><select value={speechLanguage} onChange={(event) => setSpeechLanguage(event.target.value as "auto" | "en" | "ur")}><option value="auto">Automatic detection</option><option value="en">English</option><option value="ur">Urdu</option></select></label>
                <div className="ptt-action-row">
                  {["listening", "processing", "transcribing"].includes(voiceConversationStatus?.status ?? "") || voiceConversationAutoState !== "idle" ? <button type="button" className="ptt-stop-button" onClick={() => void stopVoiceConversation()} disabled={voiceConversationBusy}>Stop Voice Conversation</button> : <button type="button" className="primary-action" onClick={() => void startVoiceConversation()} disabled={voiceConversationBusy || isGenerating || !nativePrivacyGateReady || !voicePreferences.microphonePrivacyEnabled || !voicePreferences.voiceConversationEnabled || !speechModelCatalog?.selectedModelId}>{voiceConversationBusy ? "Starting…" : "Start Voice Conversation"}</button>}
                  <button type="button" className="secondary-action" onClick={() => void refreshAudioDevices()} disabled={voiceConversationBusy || ["listening", "processing", "transcribing"].includes(voiceConversationStatus?.status ?? "")}>Refresh microphones</button>
                </div>
              </div>
              <p className="ptt-helper" role={voiceConversationStatus?.status === "failed" || voiceConversationStatus?.status === "transcription_failed" ? "alert" : "status"}>{voiceConversationNotice || (!voicePreferences.microphonePrivacyEnabled || !voicePreferences.voiceConversationEnabled ? "Enable the master microphone gate and Voice Conversation in Settings first. No microphone opens until you press Start Voice Conversation." : !speechModelCatalog?.selectedModelId ? "Choose and install a Whisper model in Settings → Speech Model Manager before starting." : "Voice Conversation captures only after your explicit start action. Audio is processed locally and discarded after transcription.")}</p>
              {voiceConversationStatus?.completedSegments ? <p className="ptt-recording-meta">Completed speech segments: {voiceConversationStatus.completedSegments} · {voiceConversationStatus.sampleRateHz ?? "—"} Hz · {voiceConversationStatus.channels ?? "—"} channel(s)</p> : null}
              {voiceConversationTranscriptDraft && <div className="ptt-transcript"><div className="ptt-transcript-heading"><strong>Review Voice Conversation transcript</strong><span>Local Whisper · not saved automatically</span></div><textarea aria-label="Edit Voice Conversation transcript before using it" value={voiceConversationTranscriptDraft} onChange={(event) => setVoiceConversationTranscriptDraft(event.target.value)} rows={4} maxLength={65536} placeholder="Recognised words will appear here…" /><div className="ptt-transcript-actions"><button type="button" className="primary-action" onClick={() => { setDraft((current) => current.trim() ? `${current.trim()}\n${voiceConversationTranscriptDraft.trim()}` : voiceConversationTranscriptDraft.trim()); setVoiceConversationNotice("Edited transcript added to your message draft. Review it before sending."); }}>Use in message draft</button><button type="button" className="primary-action" disabled={isGenerating || runtimeStatus.status !== "ready" || !voiceConversationTranscriptDraft.trim()} onClick={() => { if (isGenerating || runtimeStatus.status !== "ready") { setVoiceConversationNotice("Start the local AI model and finish any current response before sending this transcript."); return; } const form = chatFormRef.current; if (!form) { setVoiceConversationNotice("The message composer is unavailable. You can still add the transcript to the draft."); return; } pendingVoiceTranscriptRef.current = voiceConversationTranscriptDraft.trim(); form.requestSubmit(); setVoiceConversationTranscriptDraft(""); setVoiceConversationNotice("Reviewed transcript sent to the local AI response engine."); }}>Send transcript to AI</button><button type="button" className="secondary-action" onClick={() => setVoiceConversationTranscriptDraft("")}>Clear transcript</button></div></div>}
            </section>

            <section className="ptt-workspace" aria-labelledby="ptt-title">
              <div className="ptt-workspace-heading"><div><span className="eyebrow">LOCAL VOICE INPUT</span><h3 id="ptt-title">Speak to midSunday</h3><p>Short, deliberate microphone sessions. Audio stays in memory and is processed by the local Whisper engine.</p></div><span className={audioCaptureStatus?.status === "listening" ? "ptt-live-indicator active" : audioCaptureStatus?.status === "failed" ? "ptt-live-indicator failed" : "ptt-live-indicator"}><i />{audioCaptureStatus?.status === "listening" ? "Microphone active" : audioCaptureStatus?.status === "failed" ? "Capture failed" : "Mic idle"}</span></div>
              <div className="ptt-controls">
                <label className="ptt-field"><span>Microphone</span><select value={selectedAudioDeviceId} onChange={(event) => setSelectedAudioDeviceId(event.target.value)} disabled={audioCaptureStatus?.status === "listening" || speechCaptureBusy}><option value="">System default microphone</option>{audioDevices.map((device, index) => <option key={device.deviceId ?? `${device.name}-${index}`} value={device.deviceId ?? ""} disabled={!device.deviceId}>{device.name}{device.isDefault ? " (default)" : ""}</option>)}</select></label>
                <label className="ptt-field"><span>Recording limit</span><select value={speechCaptureDuration} onChange={(event) => setSpeechCaptureDuration(Number(event.target.value))} disabled={audioCaptureStatus?.status === "listening" || speechCaptureBusy}><option value={15}>15 seconds</option><option value={30}>30 seconds</option><option value={60}>1 minute</option><option value={90}>1 minute 30 seconds</option><option value={120}>2 minutes</option></select></label>
                <label className="ptt-field"><span>Recognition language</span><select value={speechLanguage} onChange={(event) => setSpeechLanguage(event.target.value as "auto" | "en" | "ur")}><option value="auto">Automatic detection</option><option value="en">English</option><option value="ur">Urdu</option></select></label>
                <div className="ptt-action-row">
                  {audioCaptureStatus?.status === "listening" ? <><button type="button" className="ptt-stop-button" onClick={() => void stopSpeechCapture()} disabled={speechCaptureBusy}>Stop microphone</button><button type="button" className="secondary-action" onClick={() => void cancelSpeechCapture()} disabled={speechCaptureBusy}>Cancel</button></> : <button type="button" className="primary-action" onClick={() => void startSpeechCapture()} disabled={speechCaptureBusy || !nativePrivacyGateReady || !voicePreferences.microphonePrivacyEnabled || !voicePreferences.pushToTalkEnabled}>{speechCaptureBusy ? "Starting…" : "Start speaking"}</button>}
                  <button type="button" className="secondary-action" onClick={() => void refreshAudioDevices()} disabled={speechCaptureBusy || audioCaptureStatus?.status === "listening"}>Refresh microphones</button>
                  {audioCaptureStatus?.audioReady && <button type="button" className="primary-action" onClick={() => void transcribeSpeechCapture()} disabled={speechTranscriptionBusy || !speechModelCatalog?.selectedModelId}>{speechTranscriptionBusy ? "Transcribing locally…" : "Transcribe locally"}</button>}
                </div>
              </div>
              <p className="ptt-helper" role={audioCaptureStatus?.status === "failed" ? "alert" : "status"}>{speechCaptureNotice || (!voicePreferences.microphonePrivacyEnabled || !voicePreferences.pushToTalkEnabled ? "Enable the master microphone gate and Push-to-Talk in Settings first. No microphone is opened until you press Start speaking." : !speechModelCatalog?.selectedModelId ? "Choose and install a Whisper model in Settings → Speech Model Manager before transcribing." : "Choose a recording length from 15 seconds to 2 minutes. Audio is accumulated in bounded callback chunks and remains temporary in memory.")}</p>
              {!speechModelCatalog?.selectedModelId && <button type="button" className="voice-settings-shortcut" onClick={() => { setSection("settings"); window.setTimeout(() => document.getElementById("speech-model-manager-settings")?.scrollIntoView({ behavior: "smooth", block: "start" }), 100); }}>Open Speech Model Manager →</button>}
              {audioCaptureStatus?.status === "listening" && <p className="ptt-recording-meta">Recording in progress · {(audioCaptureStatus.sampleCount / ((audioCaptureStatus.sampleRateHz ?? 1) * (audioCaptureStatus.channels ?? 1))).toFixed(1)}s captured · {audioCaptureStatus.sampleRateHz ?? "—"} Hz · {audioCaptureStatus.channels ?? "—"} channel(s) · stops at {speechCaptureDuration}s</p>}
              {audioCaptureStatus?.audioReady && <p className="ptt-recording-meta">Capture ready · {audioCaptureStatus.sampleCount.toLocaleString()} samples held temporarily in memory</p>}
              {speechTranscript && <div className="ptt-transcript"><div className="ptt-transcript-heading"><strong>Review your transcript</strong><span>{speechTranscript.engine} · {(speechTranscript.inputDurationMs / 1000).toFixed(1)}s</span></div><textarea aria-label="Edit speech transcript before using it" value={speechTranscriptDraft} onChange={(event) => setSpeechTranscriptDraft(event.target.value)} rows={4} maxLength={65536} placeholder="Your recognised words will appear here…" /><div className="ptt-transcript-actions"><button type="button" className="primary-action" onClick={() => { setDraft((current) => current.trim() ? `${current.trim()}\n${speechTranscriptDraft.trim()}` : speechTranscriptDraft.trim()); setSpeechCaptureNotice("Edited transcript added to your message draft. Review it before sending."); }}>Use in message draft</button><button type="button" className="secondary-action" onClick={() => { setSpeechTranscript(null); setSpeechTranscriptDraft(""); }}>Clear transcript</button></div></div>}
            </section>

            <div className="composer-wrap">
              <form ref={chatFormRef} className="composer" onSubmit={sendMessage}>
                <textarea value={draft} onChange={(event) => setDraft(event.target.value)} onKeyDown={handleComposerKey} placeholder="Message your companion…" rows={2} aria-label="Message your companion" />
                <div className="composer-tools"><div className="composer-hint"><span>↵</span> to send <span className="hint-divider">·</span> Shift + ↵ for a new line</div><div className="composer-actions">{isGenerating ? <button className="stop-button" type="button" onClick={cancelGeneration}>Stop generating</button> : <><button className="voice-settings-shortcut" type="button" title="Manage voice preferences" onClick={() => setSection("settings")}>◖ Voice settings</button><button className="send-button" type="submit" disabled={!draft.trim() || runtimeStatus.status !== "ready"} aria-label="Send message">↑</button></>}</div></div>
              </form>
              {contextUsageNotice && <p className="composer-disclaimer" role="status">{contextUsageNotice}</p>}
              <p className="composer-disclaimer">{runtimeStatus.status === "ready" ? "Local model connected · Conversations are stored on this device" : "Connect a local model in Settings to start chatting · Local conversation storage"}</p>
            </div>
          </div>
        )}

        {section === "characters" && (
          <div className="page-content">
            <p className="eyebrow">MAKE IT YOURS</p><h1>Your companions.</h1><p className="page-lead">Different ways of talking, shaped around what you need.</p>
            <div className="profile-editor">
              <h2>Companion identity</h2>
              <div className="path-field"><label htmlFor="companion-nickname">Companion nickname</label><input id="companion-nickname" value={companionSettings.companionNickname} maxLength={48} onChange={(event) => setCompanionSettings((current) => ({ ...current, companionNickname: event.target.value }))} placeholder="Sunday" /><small>The product remains named midSunday. This is the name your companion uses in conversation and greetings.</small></div>
              <button className="primary-action" type="button" onClick={() => void saveCompanionNickname()} disabled={!companionLoaded}>Save companion name</button>
            </div>
            <div className="profile-editor">
               <h2>Region & reply language</h2>
               <div className="path-field"><label htmlFor="companion-region-preference">Country / region profile</label><select id="companion-region-preference" value={companionSettings.regionPreference} onChange={(event) => setCompanionSettings((current) => ({ ...current, regionPreference: event.target.value as RegionPreference }))} disabled={!companionLoaded}><option value="auto">Automatic — use device locale and time zone</option><option value="pakistan">Pakistan</option><option value="international">Other / international</option></select><small>Automatic detection runs locally using the device language/region and time zone. The time zone is only a supporting hint. No IP address or network location lookup is used.</small></div>
               <div className="path-field"><label htmlFor="reply-language-preference">Default reply language</label><select id="reply-language-preference" value={companionSettings.replyLanguagePreference} onChange={(event) => setCompanionSettings((current) => ({ ...current, replyLanguagePreference: event.target.value as ReplyLanguagePreference }))} disabled={!companionLoaded}><option value="region-default">Use region default</option><option value="auto">Automatic — match the conversation</option><option value="english">English</option><option value="urdu">Urdu script</option><option value="roman-urdu">Roman Urdu</option></select><small>For Pakistan, the region default is Roman Urdu, even when you write in English or Urdu script. Other regions use Automatic. A clear language request applies to that reply only and never changes this saved preference. Applies to typed chat and Voice Conversation. Speech recognition language remains separate.</small></div>
               <button className="primary-action" type="button" onClick={() => void persistCompanionSettings(companionSettings)} disabled={!companionLoaded}>Save region & language</button>
             </div>
             <div className="personality-grid">
              {personalities.map((item) => <button className={personality === item.id ? "personality-card selected" : "personality-card"} key={item.id} onClick={() => void selectPersonality(item.id)} disabled={!companionLoaded}><span className="personality-mark">{item.mark}</span><strong>{item.name}</strong><small>{item.detail}</small><span className="select-state">{personality === item.id ? "Selected" : "Choose companion"}</span></button>)}
              {companionSettings.profiles.map((profile) => <button className={personality === "profile:" + profile.id ? "personality-card selected" : "personality-card"} key={profile.id} onClick={() => void selectPersonality("profile:" + profile.id)} disabled={!companionLoaded}><span className="personality-mark">✧</span><strong>{profile.name}</strong><small>Your custom character</small><span className="select-state">{personality === "profile:" + profile.id ? "Selected" : "Choose companion"}</span></button>)}
            </div>
            <div className="profile-editor greeting-editor">
              <h2>Greetings Editor</h2>
              <p className="greeting-editor-intro">Create local text greetings for each companion, language, and occasion. Untouched templates use built-in defaults.</p>
              <div className="greeting-editor-selectors">
                <div className="path-field"><label htmlFor="greeting-personality">Companion</label><select id="greeting-personality" value={greetingEditorPersonality} onChange={(event) => setGreetingEditorPersonality(event.target.value)}>
                  {personalities.map((item) => <option key={item.id} value={item.id}>{item.name}</option>)}
                  {companionSettings.profiles.map((profile) => <option key={profile.id} value={"profile:" + profile.id}>{profile.name}</option>)}
                </select></div>
                <div className="path-field"><label htmlFor="greeting-language">Language</label><select id="greeting-language" value={greetingEditorLanguage} onChange={(event) => setGreetingEditorLanguage(event.target.value as GreetingLanguage)}><option value="en">English</option><option value="ur">اردو</option><option value="roman-ur">Roman Urdu</option></select></div>
                <div className="path-field"><label htmlFor="greeting-daypart">Occasion</label><select id="greeting-daypart" value={greetingEditorDaypart} onChange={(event) => setGreetingEditorDaypart(event.target.value as GreetingDaypart)}><option value="first-launch">First app launch</option><option value="morning">Morning</option><option value="afternoon">Afternoon</option><option value="evening">Evening</option><option value="night">Night</option></select></div>
              </div>
              <div className="path-field"><label htmlFor="greeting-title">Greeting title</label><input id="greeting-title" value={greetingTitleDraft} maxLength={160} onChange={(event) => setGreetingTitleDraft(event.target.value)} placeholder="Good morning, {name}!" /><small>Use {"{companion}"} for the companion nickname and {"{name}"} for the optional preferred name.</small></div>
              <div className="path-field"><label htmlFor="greeting-subtitle">Greeting message</label><textarea id="greeting-subtitle" value={greetingSubtitleDraft} maxLength={320} rows={3} onChange={(event) => setGreetingSubtitleDraft(event.target.value)} placeholder="I'm {companion}. What's on your mind?" /></div>
              <div className="profile-actions"><button className="primary-action" type="button" onClick={() => void saveGreetingTemplate()} disabled={!companionLoaded}>Save greeting</button><button className="secondary-action" type="button" onClick={() => void resetGreetingTemplate()} disabled={!companionLoaded}>Reset to default</button></div>
              <div className="greeting-preview" aria-live="polite"><strong>Preview</strong><h3>{renderGreetingTemplate({ ...greetingEditorTemplate, title: greetingTitleDraft, subtitle: greetingSubtitleDraft }, companionSettings.companionNickname, userProfile.preferredName, userProfile.useName).title}</h3><p>{renderGreetingTemplate({ ...greetingEditorTemplate, title: greetingTitleDraft, subtitle: greetingSubtitleDraft }, companionSettings.companionNickname, userProfile.preferredName, userProfile.useName).subtitle}</p></div>
              <small>Templates are stored on this device. Built-in defaults remain available until you save an override.</small>
            </div>
            {personality === "custom" && <div className="profile-editor"><div className="path-field"><label htmlFor="custom-personality">Your companion's style instructions</label><textarea id="custom-personality" value={customPersonality} onChange={(event) => setCompanionSettings((current) => ({ ...current, customInstructions: event.target.value }))} maxLength={4000} rows={5} placeholder="Describe the tone, communication style, and helpful habits you want. Avoid adding private information." /><small>{customPersonality.length.toLocaleString()} / 4,000 characters · Saved locally when you press Save.</small></div><button className="primary-action" type="button" onClick={() => void saveCustomPersonality()}>Save custom style</button></div>}
            {personality.startsWith("profile:") && <div className="profile-editor custom-character-builder">
              <div className="profile-editor-heading"><h2>Edit custom character</h2><span className={profileHasUnsavedChanges ? "profile-save-state is-dirty" : "profile-save-state"} aria-live="polite">{profileHasUnsavedChanges ? "Unsaved changes" : "All changes saved"}</span></div>
              <div className="path-field"><label htmlFor="profile-name">Character name {dirtyProfileFields.includes("name") && <small className="profile-field-dirty">Unsaved</small>}</label><input id="profile-name" value={profileDraftName} maxLength={48} onChange={(event) => setProfileDraftName(event.target.value)} /></div>
              {profileDraftIsLegacy && <p className="settings-footnote">This character was created before structured editing was available. Its existing instructions are preserved. The structured choices below start with defaults; regenerate only if you want them to replace the current instructions.</p>}
              <h3>Structured personality choices</h3>
              <div className="builder-grid">
                <div className="path-field"><label htmlFor="edit-profile-style">Personality foundation {dirtyProfileFields.includes("foundation") && <small className="profile-field-dirty">Unsaved</small>}</label><select id="edit-profile-style" value={profilePersonalityDraft.foundation} onChange={(event) => setProfilePersonalityDraft((current) => ({ ...current, foundation: event.target.value as CustomPersonalityDraft["foundation"] }))}><option value="supportive">Supportive and encouraging</option><option value="curious">Curious and thoughtful</option><option value="playful">Playful and energetic</option><option value="calm">Calm and reassuring</option><option value="creative">Creative and imaginative</option><option value="mentor">Patient mentor</option></select></div>
                <div className="path-field"><label htmlFor="edit-profile-warmth">Warmth {dirtyProfileFields.includes("warmth") && <small className="profile-field-dirty">Unsaved</small>}</label><select id="edit-profile-warmth" value={profilePersonalityDraft.warmth} onChange={(event) => setProfilePersonalityDraft((current) => ({ ...current, warmth: event.target.value as CustomPersonalityDraft["warmth"] }))}><option value="gentle">Gentle</option><option value="balanced">Balanced</option><option value="warm">Very warm</option></select></div>
                <div className="path-field"><label htmlFor="edit-profile-humour">Humour {dirtyProfileFields.includes("humour") && <small className="profile-field-dirty">Unsaved</small>}</label><select id="edit-profile-humour" value={profilePersonalityDraft.humour} onChange={(event) => setProfilePersonalityDraft((current) => ({ ...current, humour: event.target.value as CustomPersonalityDraft["humour"] }))}><option value="none">Little or none</option><option value="light">Light humour</option><option value="playful">Playful humour</option></select></div>
                <div className="path-field"><label htmlFor="edit-profile-formality">Communication style {dirtyProfileFields.includes("formality") && <small className="profile-field-dirty">Unsaved</small>}</label><select id="edit-profile-formality" value={profilePersonalityDraft.formality} onChange={(event) => setProfilePersonalityDraft((current) => ({ ...current, formality: event.target.value as CustomPersonalityDraft["formality"] }))}><option value="casual">Casual</option><option value="balanced">Balanced</option><option value="formal">Formal</option></select></div>
                <div className="path-field"><label htmlFor="edit-profile-verbosity">Response detail {dirtyProfileFields.includes("verbosity") && <small className="profile-field-dirty">Unsaved</small>}</label><select id="edit-profile-verbosity" value={profilePersonalityDraft.verbosity} onChange={(event) => setProfilePersonalityDraft((current) => ({ ...current, verbosity: event.target.value as CustomPersonalityDraft["verbosity"] }))}><option value="concise">Concise</option><option value="balanced">Balanced</option><option value="detailed">Detailed</option></select></div>
              </div>
              <div className="path-field"><label htmlFor="edit-profile-interests">Interests or topics {dirtyProfileFields.includes("interests") && <small className="profile-field-dirty">Unsaved</small>}</label><input id="edit-profile-interests" value={profilePersonalityDraft.interests} maxLength={240} onChange={(event) => setProfilePersonalityDraft((current) => ({ ...current, interests: event.target.value }))} /></div>
              <div className="path-field"><label htmlFor="edit-profile-boundaries">Conversation preferences or boundaries {dirtyProfileFields.includes("boundaries") && <small className="profile-field-dirty">Unsaved</small>}</label><textarea id="edit-profile-boundaries" value={profilePersonalityDraft.boundaries} maxLength={400} rows={2} onChange={(event) => setProfilePersonalityDraft((current) => ({ ...current, boundaries: event.target.value }))} /></div>
              <div className="path-field"><label htmlFor="edit-profile-extra-notes">Additional style notes {dirtyProfileFields.includes("additionalNotes") && <small className="profile-field-dirty">Unsaved</small>}</label><textarea id="edit-profile-extra-notes" value={profilePersonalityDraft.additionalNotes} maxLength={1600} rows={3} onChange={(event) => setProfilePersonalityDraft((current) => ({ ...current, additionalNotes: event.target.value }))} /></div>
              <button className="secondary-action" type="button" onClick={regenerateProfileInstructions}>Regenerate instructions from choices</button>
              <div className="path-field"><label htmlFor="profile-instructions">Character style instructions (editable) {dirtyProfileFields.includes("instructions") && <small className="profile-field-dirty">Unsaved</small>}</label><textarea id="profile-instructions" value={profileDraftInstructions} maxLength={4000} rows={6} onChange={(event) => setProfileDraftInstructions(event.target.value)} /><small>{profileDraftInstructions.length.toLocaleString()} / 4,000 characters · Changes are saved only when you press Save changes.</small></div>
              <div className="profile-actions"><button className="secondary-action" type="button" onClick={() => void runCustomPersonalitySample(profileDraftName, profileDraftInstructions)} disabled={profileSampleBusy || benchmarkBusy || isGenerating || !profileDraftName.trim() || !profileDraftInstructions.trim()}>Preview with local model</button><button className="primary-action" type="button" onClick={() => void updateCustomProfile()} disabled={!profileHasUnsavedChanges}>Save changes</button><button className="secondary-action" type="button" onClick={discardCustomProfileChanges} disabled={!profileHasUnsavedChanges}>Discard changes</button><button className="danger-action" type="button" onClick={() => void deleteCustomProfile()}>Delete character</button></div>
            </div>}
            <div className="profile-editor custom-character-builder">
              <h2>Create a character</h2>
              <p className="builder-intro">Choose how this character should feel and communicate. midSunday turns these choices into local companion instructions; you can still edit the finished instructions later.</p>
              <div className="path-field"><label htmlFor="new-profile-name">Character name</label><input id="new-profile-name" value={newProfileName} maxLength={48} onChange={(event) => setNewProfileName(event.target.value)} placeholder="e.g. Study buddy" /></div>
              <div className="builder-grid">
                <div className="path-field"><label htmlFor="profile-style">Personality foundation</label><select id="profile-style" value={newProfileDraft.foundation} onChange={(event) => setNewProfileDraft((current) => ({ ...current, foundation: event.target.value as CustomPersonalityDraft["foundation"] }))}><option value="supportive">Supportive and encouraging</option><option value="curious">Curious and thoughtful</option><option value="playful">Playful and energetic</option><option value="calm">Calm and reassuring</option><option value="creative">Creative and imaginative</option><option value="mentor">Patient mentor</option></select></div>
                <div className="path-field"><label htmlFor="profile-warmth">Warmth</label><select id="profile-warmth" value={newProfileDraft.warmth} onChange={(event) => setNewProfileDraft((current) => ({ ...current, warmth: event.target.value as CustomPersonalityDraft["warmth"] }))}><option value="gentle">Gentle</option><option value="balanced">Balanced</option><option value="warm">Very warm</option></select></div>
                <div className="path-field"><label htmlFor="profile-humour">Humour</label><select id="profile-humour" value={newProfileDraft.humour} onChange={(event) => setNewProfileDraft((current) => ({ ...current, humour: event.target.value as CustomPersonalityDraft["humour"] }))}><option value="none">Little or none</option><option value="light">Light humour</option><option value="playful">Playful humour</option></select></div>
                <div className="path-field"><label htmlFor="profile-formality">Communication style</label><select id="profile-formality" value={newProfileDraft.formality} onChange={(event) => setNewProfileDraft((current) => ({ ...current, formality: event.target.value as CustomPersonalityDraft["formality"] }))}><option value="casual">Casual</option><option value="balanced">Balanced</option><option value="formal">Formal</option></select></div>
                <div className="path-field"><label htmlFor="profile-verbosity">Response detail</label><select id="profile-verbosity" value={newProfileDraft.verbosity} onChange={(event) => setNewProfileDraft((current) => ({ ...current, verbosity: event.target.value as CustomPersonalityDraft["verbosity"] }))}><option value="concise">Concise</option><option value="balanced">Balanced</option><option value="detailed">Detailed</option></select></div>
              </div>
              <div className="path-field"><label htmlFor="profile-interests">Interests or topics (optional)</label><input id="profile-interests" value={newProfileDraft.interests} maxLength={240} onChange={(event) => setNewProfileDraft((current) => ({ ...current, interests: event.target.value }))} placeholder="e.g. books, science, learning languages" /></div>
              <div className="path-field"><label htmlFor="profile-boundaries">Conversation preferences or boundaries (optional)</label><textarea id="profile-boundaries" value={newProfileDraft.boundaries} maxLength={400} rows={2} onChange={(event) => setNewProfileDraft((current) => ({ ...current, boundaries: event.target.value }))} placeholder="e.g. Avoid teasing; ask before giving advice." /></div>
              <div className="path-field"><label htmlFor="profile-extra-notes">Anything else? (optional)</label><textarea id="profile-extra-notes" value={newProfileDraft.additionalNotes} maxLength={1600} rows={3} onChange={(event) => setNewProfileDraft((current) => ({ ...current, additionalNotes: event.target.value }))} placeholder="Add a few extra style preferences. Do not include private information." /></div>
              <details className="builder-preview"><summary>Preview generated personality instructions</summary><pre>{previewCustomPersonalityInstructions(newProfileDraft)}</pre></details>
              <div className="profile-actions"><button className="secondary-action" type="button" onClick={() => void previewNewCustomProfile()} disabled={profileSampleBusy || benchmarkBusy || isGenerating || !newProfileName.trim()}>Preview with local model</button><button className="primary-action" type="button" onClick={() => void createCustomProfile()} disabled={companionSettings.profiles.length >= 20 || !companionLoaded}>Create character</button></div>
              <small>{companionSettings.profiles.length} / 20 custom characters · Stored only on this device. You can edit the generated instructions after creation.</small>
            </div>
            {profileSampleTitle && <div className="profile-editor profile-sample-preview" aria-live="polite"><div className="profile-editor-heading"><h2>Sample conversation · {profileSampleTitle}</h2>{profileSampleBusy && <span className="profile-save-state">Generating locally…</span>}</div><p className="settings-footnote">Generated by the selected local model using the current character instructions. This sample is temporary: it is not added to chat history or memory and is not sent to a cloud service. Let generation finish before starting another local response.</p>{profileSampleMessages.map((message) => <div className={"profile-sample-message profile-sample-" + message.role} key={message.id}><strong>{message.role === "user" ? "Example user" : profileSampleTitle}</strong><p>{message.content || (profileSampleBusy && message.role === "assistant" ? "Thinking…" : "")}</p></div>)}{profileSampleError && <p className="hardware-error" role="alert">{profileSampleError}</p>}</div>}
            <div className="info-strip"><span>✧</span><p>Companion choices and custom characters are saved locally. They guide new replies and are not inserted into your conversation transcript. Romantic styles remain respectful and never encourage isolation or dependency.</p></div>
            {companionNotice && <p className="companion-notice" role="status">{companionNotice}</p>}
          </div>
        )}

        {section === "settings" && (
          <div className="page-content settings-page">
            <p className="eyebrow">YOUR CONTROL CENTRE</p><h1>Settings.</h1><p className="page-lead">Clear controls. No surprises.</p>
            <PcControlSettingsPanel />
            <PcActionConfirmationPanel onSharePreview={addFilePreviewToDraft} />
            <section className="settings-section voice-settings-section" id="voice-settings">
              <div className="settings-section-title"><div><h2>Voice & microphone privacy</h2><p>Choose independently how midSunday may use voice. Every option starts off on a new installation.</p></div><span className="settings-symbol">◖</span></div>
              <div className="voice-privacy-card">
                <div className="voice-privacy-card-copy"><strong>Master microphone privacy gate</strong><p>When off, every voice mode is blocked. Turning it on only unlocks your in-app preferences; it does not start listening or grant operating-system microphone permission.</p></div>
                <button type="button" role="switch" aria-label="Master microphone privacy gate" aria-checked={voicePreferences.microphonePrivacyEnabled} disabled={!nativePrivacyGateReady} className={voicePreferences.microphonePrivacyEnabled ? "toggle on" : "toggle"} onClick={() => { void synchronizeNativePrivacyGate(!voicePreferences.microphonePrivacyEnabled, true); }}><i /></button>
              </div>
              <p className="voice-home-note" role="status">{privacyGateNotice}</p>
              {!nativePrivacyGateReady && privacyGateNotice.startsWith("Could not synchronize") && <button type="button" className="secondary-button" onClick={() => { void synchronizeNativePrivacyGate(voicePreferences.microphonePrivacyEnabled, false); }}>Retry privacy synchronization</button>}
              <div className="voice-mode-settings-list">
                <div className="setting-row"><div><strong>Awareness</strong><p>Optional ambient voice awareness. It must never run while disabled, and enabling this preference does not start microphone capture.</p></div><button type="button" role="switch" aria-label="Enable Awareness voice mode" aria-checked={voicePreferences.awarenessEnabled} disabled={!nativePrivacyGateReady || (!voicePreferences.microphonePrivacyEnabled && !voicePreferences.awarenessEnabled)} className={voicePreferences.awarenessEnabled ? "toggle on" : "toggle"} onClick={() => { void updateNativeVoiceMode("awareness", !voicePreferences.awarenessEnabled); }}><i /></button></div>
                <div className="awareness-capture-card"><div className="awareness-capture-heading"><strong>Awareness microphone session</strong><span className={awarenessCaptureStatus?.status==="listening"?"awareness-live-indicator is-live":"awareness-live-indicator"}>{awarenessCaptureStatus?.status==="listening"?"MICROPHONE ACTIVE":awarenessCaptureStatus?.status==="failed"?"Needs attention":"Stopped"}</span></div><p>Start only when you want Awareness active. It detects speech activity locally; it does not transcribe, save recordings, or create memories. Stop it at any time.</p><div className="awareness-capture-actions"><button type="button" className="primary-action" onClick={()=>void startAwarenessCapture()} disabled={awarenessCaptureBusy||awarenessCaptureStatus?.status==="listening"||!nativePrivacyGateReady||!voicePreferences.microphonePrivacyEnabled||!voicePreferences.awarenessEnabled}>Start Awareness</button><button type="button" className="secondary-button" onClick={()=>void stopAwarenessCapture()} disabled={awarenessCaptureBusy||awarenessCaptureStatus?.status!=="listening"}>Stop Awareness</button></div><p className="awareness-capture-status" role="status">{awarenessCaptureNotice}</p>{awarenessCaptureStatus?.status==="listening"&&<small>Speech activity events: {awarenessCaptureStatus.speechStarts} detected · {awarenessCaptureStatus.speechEnds} ended</small>}</div>
                <div className="setting-row"><div><strong>Voice Conversation</strong><p>Hands-free, natural multi-turn voice conversation without repeated push-to-talk presses.</p></div><button type="button" role="switch" aria-label="Enable Voice Conversation mode" aria-checked={voicePreferences.voiceConversationEnabled} disabled={!nativePrivacyGateReady || (!voicePreferences.microphonePrivacyEnabled && !voicePreferences.voiceConversationEnabled)} className={voicePreferences.voiceConversationEnabled ? "toggle on" : "toggle"} onClick={() => { void updateNativeVoiceMode("voiceConversation", !voicePreferences.voiceConversationEnabled); }}><i /></button></div>
                <div className="setting-row"><div><strong>Push-to-Talk</strong><p>Optional deliberate microphone sessions. It is not required to use the other voice modes.</p></div><button type="button" role="switch" aria-label="Enable Push-to-Talk mode" aria-checked={voicePreferences.pushToTalkEnabled} disabled={!nativePrivacyGateReady || (!voicePreferences.microphonePrivacyEnabled && !voicePreferences.pushToTalkEnabled)} className={voicePreferences.pushToTalkEnabled ? "toggle on" : "toggle"} onClick={() => { void updateNativeVoiceMode("pushToTalk", !voicePreferences.pushToTalkEnabled); }}><i /></button></div>
              </div>
              <div className="model-kv-estimate">
                <strong>Spoken reply voice</strong>
                <p>Choose a voice already installed by your operating system. The default option follows the system's current voice. midSunday does not download voices or send speech text to a cloud service.</p>
                <div className="path-field">
                  <label htmlFor="speech-output-voice">Installed system voice</label>
                  <select id="speech-output-voice" value={speechOutputVoiceId} onChange={(event) => chooseSpeechOutputVoice(event.target.value)}>
                    <option value="">System default</option>
                    {speechOutputVoices.map((voice) => <option key={voice.id} value={voice.id}>{voice.name}{voice.language ? " · " + voice.language : ""}</option>)}
                  </select>
                </div>
                <div className="runtime-actions"><button type="button" className="secondary-action" onClick={() => void refreshSpeechOutputVoices()} disabled={speechOutputVoicesBusy}>{speechOutputVoicesBusy ? "Checking voices…" : "Refresh installed voices"}</button><span className="settings-footnote">{speechOutputVoicesNotice}</span></div>
                <p className="settings-footnote">Voice availability and pronunciation depend on voices installed in Windows, macOS, or Linux. A listed voice is not a guarantee of Urdu or Roman Urdu quality. This setting affects both message playback and Voice Conversation replies.</p>
              </div>
              <div className="voice-engine-notice" role="status"><strong>Voice Conversation and Push-to-Talk are connected.</strong><p>The chat workspace supports Push-to-Talk and hands-free Voice Conversation. Awareness now has a separate explicit local VAD listening session; it does not yet transcribe speech or create memories. The operating system may request microphone permission when you start a session; no mode can bypass the master privacy gate.</p></div>
              <p className="settings-footnote">You may enable any combination, or leave all three off. Turning the master privacy gate off blocks all modes immediately while preserving your individual preferences. Changes persist across app restarts.</p>
            </section>
            <section className="settings-section appearance-section">
              <div className="settings-section-title"><div><h2>Appearance & themes</h2><p>Preview a theme first, then apply it when you are happy. Your choice stays on this device.</p></div><span className="settings-symbol">◐</span></div>
              <div className="appearance-theme-grid" role="group" aria-label="Choose a colour theme">
                {APPEARANCE_THEMES.map((theme) => <button key={theme.id} type="button" className={previewThemeId === theme.id ? "appearance-theme-option selected" : "appearance-theme-option"} aria-pressed={previewThemeId === theme.id} onClick={() => { setPendingThemeId(theme.id); setCustomThemeNotice(""); }}>
                  <span className="appearance-theme-card-heading"><span className="appearance-theme-swatch" style={{ backgroundColor: theme.swatch }} /><span className="appearance-theme-copy"><strong>{theme.name}</strong><small>{theme.description}</small></span><span className="appearance-theme-check" aria-hidden="true">{appearanceTheme === theme.id ? "✓" : ""}</span></span>
                  <span className="appearance-theme-preview" aria-hidden="true" style={{ backgroundColor: theme.preview["--app-bg"], borderColor: theme.preview["--line"] }}>
                    <span className="appearance-theme-preview-sidebar" style={{ backgroundColor: theme.preview["--sidebar-bg"] }}><span style={{ backgroundColor: theme.preview["--green"] }} /><i /><i /><i /></span>
                    <span className="appearance-theme-preview-content"><span className="appearance-theme-preview-title" style={{ backgroundColor: theme.preview["--text-main"] }} /><span className="appearance-theme-preview-message" style={{ backgroundColor: theme.preview["--panel"], borderColor: theme.preview["--line"] }}><i style={{ backgroundColor: theme.preview["--muted"] }} /><i style={{ backgroundColor: theme.preview["--muted"] }} /></span><span className="appearance-theme-preview-reply" style={{ backgroundColor: theme.preview["--green"], color: theme.preview["--on-accent"] }}>Aa</span></span>
                  </span>
                </button>)}
              </div>
              <div className="theme-preview-stage" aria-label={previewThemeName + " full interface preview"}>
                <div className="theme-preview-stage-heading"><div><strong>{pendingThemeId ? "Previewing " : "Current theme: "}{previewThemeName}</strong><small>{pendingThemeId ? "Your current appearance has not changed yet." : "This is the theme currently applied to midSunday."}</small></div><span className="theme-preview-stage-chip">{pendingThemeId ? "Not applied" : "Active"} · {previewAppearanceMode === "light" ? "Light preview" : "Dark preview"}</span></div>
                <div className="theme-preview-window" style={{ backgroundColor: previewThemeTokens["--app-bg"], color: previewThemeTokens["--text-main"], borderColor: previewThemeTokens["--line"] }}>
                  <div className="theme-preview-window-sidebar" style={{ backgroundColor: previewThemeTokens["--sidebar-bg"], borderColor: previewThemeTokens["--line"] }}>
                    <strong style={{ color: previewThemeTokens["--text-main"] }}>midSunday</strong><span style={{ backgroundColor: previewThemeTokens["--green"], color: previewThemeTokens["--on-accent"] }}>◉ Chat</span><i /><i /><i />
                  </div>
                  <div className="theme-preview-window-main">
                    <div className="theme-preview-window-top"><strong style={{ color: previewThemeTokens["--text-main"] }}>Your workspace</strong><small style={{ color: previewThemeTokens["--muted"] }}>A calmer space to think</small></div>
                    <div className="theme-preview-window-message" style={{ backgroundColor: previewThemeTokens["--panel"], borderColor: previewThemeTokens["--line"] }}><strong style={{ color: previewThemeTokens["--text-main"] }}>Hello there!</strong><span style={{ color: previewThemeTokens["--muted"] }}>Your conversations and tools live here.</span></div>
                    <div className="theme-preview-window-reply" style={{ backgroundColor: previewThemeTokens["--green"], color: previewThemeTokens["--on-accent"] }}>Ready when you are</div>
                  </div>
                </div>
                <div className="theme-preview-stage-actions">
                  {pendingThemeId && <>
                    <button type="button" className="primary-action" onClick={applyPendingTheme}>Apply theme</button>
                    <button type="button" className="secondary-action" onClick={cancelThemePreview}>Cancel preview</button>
                  </>}
                  {previousAppearanceTheme && !pendingThemeId && <button type="button" className="secondary-action" onClick={revertLastTheme}>Revert to previous theme</button>}
                </div>
              </div>
              <section className="custom-theme-creator" aria-labelledby="custom-theme-heading">
                <div className="custom-theme-heading">
                  <div><h3 id="custom-theme-heading">Create your own theme</h3><p>Choose any colour family, including red. Your themes stay on this device.</p></div>
                  <span className="custom-theme-count">{customThemes.length}/{12}</span>
                </div>
                <div className="custom-theme-mode" role="group" aria-label="Theme creator mode">
                  <button type="button" className={customThemeEditorMode === "simple" ? "appearance-mode-option active" : "appearance-mode-option"} aria-pressed={customThemeEditorMode === "simple"} onClick={() => setCustomThemeEditorMode("simple")}>Simple</button>
                  <button type="button" className={customThemeEditorMode === "advanced" ? "appearance-mode-option active" : "appearance-mode-option"} aria-pressed={customThemeEditorMode === "advanced"} onClick={() => setCustomThemeEditorMode("advanced")}>Advanced</button>
                </div>
                <div className="custom-theme-editor">
                  <label className="path-field"><span>Theme name</span><input value={customThemeName} onChange={(event) => setCustomThemeName(event.target.value)} maxLength={32} placeholder="e.g. Ruby Sunset" /></label>
                  <div className="custom-theme-colour-fields">
                    <label className="custom-theme-colour-field"><span>{customThemeEditorMode === "simple" ? "Theme colour" : "Base colour"}</span><span className="custom-theme-colour-input"><input type="color" aria-label="Theme base colour" value={normalizeHex(customThemeBase) ?? "#b42335"} onChange={(event) => { setCustomThemeBase(event.target.value); if (customThemeEditorMode === "simple") setCustomThemeAccent(event.target.value); }} /><input aria-label="Theme base colour hex" value={customThemeBase} onChange={(event) => setCustomThemeBase(event.target.value)} maxLength={7} /></span></label>
                    {customThemeEditorMode === "advanced" && <>
                      <label className="custom-theme-colour-field"><span>Accent colour</span><span className="custom-theme-colour-input"><input type="color" aria-label="Theme accent colour" value={normalizeHex(customThemeAccent) ?? "#b42335"} onChange={(event) => setCustomThemeAccent(event.target.value)} /><input aria-label="Theme accent colour hex" value={customThemeAccent} onChange={(event) => setCustomThemeAccent(event.target.value)} maxLength={7} /></span></label>
                      <label className="custom-theme-colour-field"><span>Neutral surfaces</span><span className="custom-theme-colour-input"><input type="color" aria-label="Neutral surface colour" value={normalizeHex(customThemeNeutral) ?? "#53645a"} onChange={(event) => setCustomThemeNeutral(event.target.value)} /><input aria-label="Neutral surface colour hex" value={customThemeNeutral} onChange={(event) => setCustomThemeNeutral(event.target.value)} maxLength={7} /></span></label>
                    </>}
                  </div>
                  <div className="custom-theme-live-preview" aria-label="Live custom theme interface preview">
                    <div className="theme-preview-stage-heading"><div><strong>{customThemeDraft.name}</strong><small>Live preview · updates as you change colours</small></div><span className="theme-preview-stage-chip">{previewAppearanceMode === "light" ? "Light" : "Dark"}</span></div>
                    <div className="theme-preview-window" style={{ backgroundColor: customThemeDraftTokens["--app-bg"], color: customThemeDraftTokens["--text-main"], borderColor: customThemeDraftTokens["--line"] }}>
                      <div className="theme-preview-window-sidebar" style={{ backgroundColor: customThemeDraftTokens["--sidebar-bg"], borderColor: customThemeDraftTokens["--line"] }}>
                        <strong style={{ color: customThemeDraftTokens["--text-main"] }}>midSunday</strong><span style={{ backgroundColor: customThemeDraftTokens["--green"], color: customThemeDraftTokens["--on-accent"] }}>◉ Chat</span><i /><i /><i />
                      </div>
                      <div className="theme-preview-window-main">
                        <div className="theme-preview-window-top"><strong style={{ color: customThemeDraftTokens["--text-main"] }}>Your workspace</strong><small style={{ color: customThemeDraftTokens["--muted"] }}>A calmer space to think</small></div>
                        <div className="theme-preview-window-message" style={{ backgroundColor: customThemeDraftTokens["--panel"], borderColor: customThemeDraftTokens["--line"] }}><strong style={{ color: customThemeDraftTokens["--text-main"] }}>Hello there!</strong><span style={{ color: customThemeDraftTokens["--muted"] }}>Your conversations and tools live here.</span></div>
                        <div className="theme-preview-window-reply" style={{ backgroundColor: customThemeDraftTokens["--green"], color: customThemeDraftTokens["--on-accent"] }}>Ready when you are</div>
                      </div>
                    </div>
                  </div>
                  <div className={"custom-theme-contrast-report " + (customThemeContrastFailures.length ? "has-contrast-issues" : "contrast-ok")} role="status" aria-live="polite">
                    <strong>{customThemeContrastFailures.length === 0 ? "Preview text contrast checks passed" : customThemeContrastFailures.length + " preview text contrast check" + (customThemeContrastFailures.length === 1 ? " needs" : "s need") + " attention"}</strong>
                    <span>WCAG AA 4.5:1 target · {customThemeContrastChecks.length} representative text/background pairs checked</span>
                    {customThemeContrastFailures.length > 0 && <ul>{customThemeContrastFailures.map((check) => <li key={check.foreground + check.background}>{check.foreground.replace("--", "")} on {check.background.replace("--", "")}: {check.ratio.toFixed(2)}:1</li>)}</ul>}
                  </div>
                  <div className="custom-theme-actions">
                    <button type="button" className="primary-action" onClick={saveCustomTheme} disabled={!customThemeName.trim()}>Save & preview theme</button>
                    <button type="button" className="secondary-action" onClick={resetCustomThemeDraft}>New theme</button>
                  </div>
                  {!hasAccessibleAccentText(customThemeEditorMode === "simple" ? customThemeBase : customThemeAccent) && <p className="custom-theme-warning" role="status">This accent needs a contrast adjustment before it can be saved. Choose a noticeably darker or lighter colour.</p>}
                </div>
                <div className="custom-theme-transfer-actions">
                  <button type="button" className="secondary-action" onClick={exportSavedCustomThemes} disabled={customThemes.length === 0}>Export themes</button>
                  <label className="secondary-action custom-theme-import-label">Import themes<input type="file" accept="application/json,.json" onChange={importCustomThemeFile} /></label>
                  <small>Portable JSON · palette colours and names only · sharing the file is your choice.</small>
                </div>
                {customThemes.length > 0 && <div className="custom-theme-saved-list">
                  <h4>Your saved themes</h4>
                  {customThemes.map((theme) => <div className="custom-theme-saved-row" key={theme.id}>
                    <span className="appearance-theme-swatch" style={{ backgroundColor: theme.base }} />
                    <span className="custom-theme-saved-name"><strong>{theme.name}</strong><small>{theme.accent.toUpperCase()} accent</small></span>
                    <span className="custom-theme-saved-preview" aria-label={theme.name + " palette preview"} style={{ backgroundColor: buildCustomThemeTokens(theme, previewAppearanceMode)["--app-bg"], borderColor: buildCustomThemeTokens(theme, previewAppearanceMode)["--line"] }}>
                      <i style={{ backgroundColor: buildCustomThemeTokens(theme, previewAppearanceMode)["--sidebar-bg"] }} /><i style={{ backgroundColor: buildCustomThemeTokens(theme, previewAppearanceMode)["--green"] }} /><i style={{ backgroundColor: buildCustomThemeTokens(theme, previewAppearanceMode)["--panel"] }} />
                    </span>
                    <button type="button" className="secondary-action" onClick={() => { setPendingThemeId(theme.id); setCustomThemeNotice(""); }}>Apply</button>
                    <button type="button" className="secondary-action" onClick={() => beginCustomThemeEdit(theme)}>Edit</button>
                    <button type="button" className="secondary-action" onClick={() => duplicateCustomTheme(theme)} disabled={customThemes.length >= 12}>Duplicate</button>
                    <button type="button" className="secondary-action danger-action" onClick={() => deleteCustomTheme(theme)}>Delete</button>
                  </div>)}
                </div>}
                {customThemeNotice && <p className="memory-notice" role="status">{customThemeNotice}</p>}
                <p className="settings-footnote">Simple mode builds a coordinated palette from one colour. Advanced mode also lets you tune the accent and neutral surfaces. Custom palettes include light and dark variants and use local storage only.</p>
              </section>
              <div className="appearance-mode-row"><div><strong>Appearance mode</strong><p>Follow your operating system or choose a mode manually.</p></div><div className="appearance-mode-options" role="group" aria-label="Choose appearance mode">
                {(["system", "light", "dark"] as AppearanceMode[]).map((mode) => <button key={mode} type="button" className={appearanceMode === mode ? "appearance-mode-option active" : "appearance-mode-option"} aria-pressed={appearanceMode === mode} onClick={() => setAppearanceMode(mode)}>{mode === "system" ? "Follow system" : mode === "light" ? "Light" : "Dark"}</button>)}
              </div></div>
              <div className="accessibility-controls">
                <div className="accessibility-control-row"><div><strong>Text size</strong><p>Make interface text easier to read.</p></div><div className="appearance-mode-options" role="group" aria-label="Choose interface text size">
                  {(["standard", "large", "largest"] as TextSize[]).map((size) => <button key={size} type="button" className={appearanceTextSize === size ? "appearance-mode-option active" : "appearance-mode-option"} aria-pressed={appearanceTextSize === size} onClick={() => setAppearanceTextSize(size)}>{size === "standard" ? "Standard" : size === "large" ? "Large" : "Largest"}</button>)}
                </div></div>
                <div className="accessibility-control-row"><div><strong>Interface spacing</strong><p>Choose a roomier or more compact layout.</p></div><div className="appearance-mode-options" role="group" aria-label="Choose interface spacing">
                  {(["comfortable", "compact"] as InterfaceDensity[]).map((density) => <button key={density} type="button" className={interfaceDensity === density ? "appearance-mode-option active" : "appearance-mode-option"} aria-pressed={interfaceDensity === density} onClick={() => setInterfaceDensity(density)}>{density === "comfortable" ? "Comfortable" : "Compact"}</button>)}
                </div></div>
                <label className="accessibility-toggle-row"><span><strong>Reduce motion</strong><small>Minimise animations and transitions across the interface.</small></span><input type="checkbox" checked={reduceMotion} onChange={(event) => setReduceMotion(event.target.checked)} /></label>
              </div>
              <p className="settings-footnote">Theme, text size, spacing and motion preferences are stored locally in this app. They do not change conversations, companion personality, privacy settings or model behaviour.</p>
            </section>
            <section className="settings-section">
              <div className="settings-section-title"><div><h2>About you</h2><p>Choose how midSunday addresses you. This profile stays on this device.</p></div><span className="settings-symbol">◎</span></div>
              <div className="path-field"><label htmlFor="preferred-name">What should midSunday call you?</label><input id="preferred-name" value={userProfileDraft.preferredName} onChange={(event) => setUserProfileDraft((current) => ({ ...current, preferredName: event.target.value }))} maxLength={48} placeholder="Your name or nickname" autoComplete="off" /></div>
              <div className="setting-row"><div><strong>Use my preferred name in conversations</strong><p>midSunday will use it naturally from time to time, not in every message.</p></div><button className={userProfileDraft.useName && userProfileDraft.preferredName.trim() ? "toggle on" : "toggle"} role="switch" aria-checked={userProfileDraft.useName && !!userProfileDraft.preferredName.trim()} disabled={!userProfileDraft.preferredName.trim()} onClick={() => setUserProfileDraft((current) => ({ ...current, useName: !current.useName }))}><i /></button></div>
              <div className="runtime-actions"><button className="primary-action" type="button" onClick={() => void saveUserProfile()} disabled={userProfileBusy}>{userProfileBusy ? "Saving…" : "Save profile"}</button></div>
              {userProfileNotice && <p className="memory-notice" role="status">{userProfileNotice}</p>}
              <p className="settings-footnote">A nickname is fine; you do not need to provide your legal name. You can leave this blank or turn name use off at any time.</p>
            </section>
            <section id="local-ai-settings" tabIndex={-1} className="settings-section runtime-settings"><div className="settings-section-title"><div><h2>Local AI engine</h2><p>Connect an existing llama.cpp server executable and a GGUF model stored on this device.</p></div><span className="settings-symbol">◈</span></div>
              <div className="runtime-status-line"><span className={runtimeStatus.status === "ready" || runtimeStatus.status === "generating" ? "core-dot good" : runtimeStatus.status === "failed" ? "core-dot bad" : "core-dot"} />Engine status: <strong>{runtimeStatus.status}</strong></div>
              {runtimeStatus.status === "failed" && <RuntimeFailureNotice />}
              <div className="model-kv-estimate">
                <strong>Local engine usage · this app session</strong>
                <p className="settings-footnote">Content-free totals since midSunday was opened. Prompts and generated text are not stored in these counters; values reset when the app restarts.</p>
                <div className="model-kv-grid">
                  <span>Completed replies<strong>{runtimeStatus.usage.completedGenerations.toLocaleString()}</strong></span>
                  <span>Cancelled replies<strong>{runtimeStatus.usage.cancelledGenerations.toLocaleString()}</strong></span>
                  <span>Failed replies<strong>{runtimeStatus.usage.failedGenerations.toLocaleString()}</strong></span>
                  <span>Total generation time<strong>{formatDuration(Math.floor(runtimeStatus.usage.totalGenerationDurationMs / 1000))}</strong></span>
                  <span>Generated text volume<strong>{formatModelSize(runtimeStatus.usage.totalResponseBytes)}</strong></span>
                  <span>Last generation<strong>{runtimeStatus.usage.lastGenerationAtUnixSeconds === null ? "Not yet used" : new Date(runtimeStatus.usage.lastGenerationAtUnixSeconds * 1000).toLocaleTimeString()}</strong></span>
                </div>
              </div>
              <div className="model-kv-estimate benchmark-panel">
                <strong>Local performance benchmark · suite 1.0.0</strong>
                <p className="settings-footnote">Runs six fixed synthetic cases against the active local model. Each case has one warm-up and three measured generations (24 generations total). English, Urdu script, Roman Urdu and Urdu-English prompts are included. The generated answers are discarded; only numeric measurements and case IDs are retained.</p>
                <div className="runtime-actions">
                  <button type="button" className="primary-action" onClick={() => void runLocalBenchmark()} disabled={benchmarkBusy || runtimeBusy || isGenerating || runtimeStatus.status !== "ready"}>
                    {benchmarkBusy ? "Benchmark running…" : "Run local benchmark"}
                  </button>
                  {benchmarkBusy && <button type="button" className="secondary-action" onClick={() => void cancelLocalBenchmark()}>Cancel benchmark</button>}
                </div>
                {benchmarkProgress && <div className="setup-check-results" role="status" aria-live="polite">
                  <strong>{benchmarkBusy ? "Benchmark progress · " + benchmarkProgress.completedRuns + "/" + benchmarkProgress.totalRuns : "Benchmark " + benchmarkProgress.status}</strong>
                  <p>{benchmarkProgress.message}</p>
                  {benchmarkBusy && <div className="system-monitor-track" role="meter" aria-label="Benchmark progress" aria-valuemin={0} aria-valuemax={benchmarkProgress.totalRuns} aria-valuenow={benchmarkProgress.completedRuns}>
                    <i style={{ width: (benchmarkProgress.totalRuns > 0 ? Math.min(100, benchmarkProgress.completedRuns / benchmarkProgress.totalRuns * 100) : 0) + "%" }} />
                  </div>}
                  {benchmarkProgress.caseId && <p className="settings-footnote">Current case: {benchmarkProgress.caseId.replace(/-/g, " ")} · {benchmarkProgress.isWarmup ? "warm-up" : "measured run"} {benchmarkProgress.currentRun}</p>}
                </div>}
                {benchmarkError && <p className="runtime-error" role="alert">{benchmarkError}</p>}
                <div className="memory-list-heading"><strong>Saved benchmark history</strong><div className="runtime-actions">
                  <button type="button" className="secondary-action" onClick={() => void refreshLocalBenchmarkHistory()} disabled={benchmarkHistoryBusy}>{benchmarkHistoryBusy?"Refreshing…":"Refresh"}</button>
                  <button type="button" className="secondary-action" onClick={() => void importLocalBenchmarkHistory()} disabled={benchmarkHistoryBusy}>{benchmarkHistoryBusy?"Working…":"Import JSON"}</button>
                  <button type="button" className="secondary-action" onClick={() => void exportLocalBenchmarkHistory()} disabled={benchmarkHistoryBusy||!benchmarkHistory.length}>{benchmarkHistoryBusy?"Working…":"Export JSON"}</button>
                  <button type="button" className="danger-action" onClick={() => void clearLocalBenchmarkHistory()} disabled={benchmarkHistoryBusy||!benchmarkHistory.length}>Clear all</button>
                </div></div>
                <p className="settings-footnote">Up to 30 reports are kept in a private database on this device. Only run metadata, coarse hardware context, and aggregate measurements are saved; prompts, generated answers, raw samples, conversations, memories, hostnames, usernames, serial numbers, and local paths are excluded. History is not uploaded or included in conversation exports.</p>
                {!!benchmarkHistory.length && <div className="runtime-actions" aria-label="Filter benchmark history">
                  <input type="search" value={benchmarkHistorySearch} onChange={event=>setBenchmarkHistorySearch(event.target.value)} placeholder="Search model, runtime, CPU, GPU, RAM, OS, settings, cases, run counts, metric ranges, GPU status…" aria-label="Search benchmark history" />
                  <select value={benchmarkHistoryStatusFilter} onChange={event=>setBenchmarkHistoryStatusFilter(event.target.value as "all" | "completed" | "cancelled" | "failed")} aria-label="Filter benchmark status"><option value="all">All statuses</option><option value="completed">Completed</option><option value="cancelled">Cancelled</option><option value="failed">Failed</option></select>
                  <select value={benchmarkHistorySort} onChange={event=>setBenchmarkHistorySort(event.target.value as BenchmarkHistorySort)} aria-label="Sort benchmark history"><option value="newest">Newest first</option><option value="oldest">Oldest first</option><option value="status">Status</option></select>
                  <span className="settings-footnote">{filterAndSortBenchmarkHistory(benchmarkHistory,{query:benchmarkHistorySearch,status:benchmarkHistoryStatusFilter,sort:benchmarkHistorySort}).length} of {benchmarkHistory.length} reports</span>
                  {(benchmarkHistorySearch || benchmarkHistoryStatusFilter !== "all" || benchmarkHistorySort !== "newest") && <button type="button" className="secondary-action" onClick={() => { setBenchmarkHistorySearch(""); setBenchmarkHistoryStatusFilter("all"); setBenchmarkHistorySort("newest"); }}>Reset filters</button>}
                </div>}
                {benchmarkHistoryError&&<p className="runtime-error" role="alert">{benchmarkHistoryError}</p>}
                {benchmarkHistoryStatus&&<p className="settings-footnote" role="status">{benchmarkHistoryStatus}</p>}
                {!benchmarkHistory.length?<p className="settings-footnote">{benchmarkHistoryBusy?"Loading saved reports…":"No saved benchmark reports yet."}</p>:filterAndSortBenchmarkHistory(benchmarkHistory,{query:benchmarkHistorySearch,status:benchmarkHistoryStatusFilter,sort:benchmarkHistorySort}).length === 0 ? <p className="settings-footnote">No reports match these filters. Try a different search or reset the filters.</p> : filterAndSortBenchmarkHistory(benchmarkHistory,{query:benchmarkHistorySearch,status:benchmarkHistoryStatusFilter,sort:benchmarkHistorySort}).map(entry=><details className="setup-check-results" key={entry.id}>
                  <summary>{new Date(entry.startedAtUnixSeconds*1000).toLocaleString()} · {entry.status} · suite {entry.suiteVersion}</summary>
                  {entry.status==="failed"&&<p className="settings-footnote" role="status">This benchmark stopped because a generation failed. The measurements below are partial observations only and are not eligible for completed-run comparisons.</p>}
                  {entry.status==="cancelled"&&<p className="settings-footnote" role="status">This benchmark was cancelled. The measurements below may be partial observations and are not eligible for completed-run comparisons.</p>}
                  <div className="model-kv-grid"><span>Completed generations<strong>{entry.completedRuns}/{entry.totalRuns}</strong></span><span>Context<strong>{entry.contextTokens.toLocaleString()} tokens</strong></span><span>Configured CPU threads<strong>{entry.cpuThreads===null?"Unavailable (legacy)":entry.cpuThreads===0?"Automatic":entry.cpuThreads+" threads"}</strong></span><span>Model file size<strong>{entry.modelFileSizeBytes===null?"Unavailable":formatModelSize(entry.modelFileSizeBytes)}</strong></span><span>Model fingerprint<strong>{entry.modelSha256?entry.modelSha256.slice(0,16)+"…":"Unavailable (legacy report)"}</strong></span><span>Runtime executable fingerprint<strong>{entry.runtimeSha256?entry.runtimeSha256.slice(0,16)+"…":"Unavailable (legacy report)"}</strong></span><span>Benchmark machine<strong>{entry.environment?[entry.environment.osName,entry.environment.osVersion,entry.environment.architecture].filter(Boolean).join(" · "):"Unavailable (older report)"}</strong></span><span>CPU<strong>{entry.environment?.cpuBrand||"Unavailable"}</strong></span><span>Processors<strong>{entry.environment?(entry.environment.logicalProcessors===null?"Unavailable":entry.environment.logicalProcessors+" logical")+" · "+(entry.environment.physicalCores===null?"physical count unavailable":entry.environment.physicalCores+" physical"):"Unavailable"}</strong></span><span>Installed RAM<strong>{entry.environment?.totalMemoryBytes?formatModelSize(entry.environment.totalMemoryBytes):"Unavailable"}</strong></span><span>GPU inventory<strong>{entry.environment?.gpu?.status=== "detected"?entry.environment.gpu.adapters.map(adapter=>adapter.name).join(" · "):entry.environment?.gpu?.status||"Unavailable (legacy report)"}</strong></span><span>GPU memory budgets<strong>{entry.environment?.gpu?.adapters?.map(adapter=>adapter.memoryBudget.local?formatModelSize(adapter.memoryBudget.local.budgetBytes)+" local budget":"Local budget unavailable").join(" · ")||"Unavailable"}</strong></span><span>Same-model comparisons<strong>{entry.modelSha256?benchmarkHistory.filter(other=>other.id!==entry.id&&other.modelSha256===entry.modelSha256&&compareBenchmarkReports(entry,other).comparable).length:"0 — identity unavailable"}</strong></span><span>Cross-model comparisons<strong>{entry.modelSha256?benchmarkHistory.filter(other=>other.id!==entry.id&&other.modelSha256!==entry.modelSha256&&compareBenchmarkModelReports(entry,other).comparable).length:"0 — identity unavailable"}</strong></span><span>Measured repetitions<strong>{entry.options.measuredRunsPerCase} per case</strong></span></div>

                  {entry.status === "completed" && hasBenchmarkHistoryComparisonIdentity(entry) && (() => {
                    const eligibility = getBenchmarkHistoryComparisonEligibility(benchmarkHistory, entry.id);
                    return <div className="benchmark-baseline-eligibility">
                      <div className="runtime-actions" aria-label="Choose benchmark comparison baseline">
                        <label>Compare with
                          <select value={benchmarkComparisonSelection[entry.id] ? String(benchmarkComparisonSelection[entry.id]) : ""} onChange={event => setBenchmarkComparisonSelection(current => ({ ...current, [entry.id]: Number(event.target.value) || 0 }))}>
                            <option value="">Choose another report…</option>
                            {eligibility.candidates.map(other => <option key={other.id} value={other.id}>{new Date(other.startedAtUnixSeconds * 1000).toLocaleString()} · {other.modelSha256 === entry.modelSha256 ? "same model" : "different model"} · {other.modelSha256?.slice(0, 12)}…</option>)}
                          </select>
                        </label>
                      </div>
                      {eligibility.selectedReportReason && <p className="settings-footnote" role="status">{eligibility.selectedReportReason}</p>}
                      {eligibility.candidates.length === 0 && !eligibility.selectedReportReason && <p className="settings-footnote" role="status">No compatible baseline reports are available yet. Other saved reports remain in history; they are excluded here because they do not meet the comparison requirements.</p>}
                      {eligibility.exclusionReasons.length > 0 && <details className="settings-footnote">
                        <summary>Why other reports are not listed ({eligibility.exclusionReasons.reduce((sum, item) => sum + item.count, 0)})</summary>
                        <ul>{eligibility.exclusionReasons.map(item => <li key={item.reason}>{item.count} report(s): {item.reason}</li>)}</ul>
                      </details>}
                    </div>;
                  })()}
                  {renderSelectedBenchmarkComparison(entry)}
                  {entry.summaries.map(summary=><div key={summary.caseId}><strong>{summary.caseId.replace(/-/g," ")}</strong><p>Generation duration: {formatBenchmarkMetric(summary.generationDurationMs,"ms")}</p><p>First content: {formatBenchmarkMetric(summary.firstContentLatencyMs,"ms")}</p><p>End-to-end output rate: {formatBenchmarkMetric(summary.endToEndOutputTokensPerSecondMilli,"tokens/s",1000)}</p><p>Peak sampled resident memory: {summary.peakResidentBytes===null?"Unavailable":formatModelSize(summary.peakResidentBytes)}</p><p>Peak sampled virtual memory: {summary.peakVirtualBytes===null?"Unavailable":formatModelSize(summary.peakVirtualBytes)}</p></div>)}
                  <button type="button" className="danger-action" onClick={()=>void deleteLocalBenchmarkHistory(entry.id)} disabled={benchmarkHistoryBusy}>Delete this report</button>
                </details>)}

                {benchmarkReport && <>
                  <div className="model-kv-grid">
                    <span>Run status<strong>{benchmarkReport.status}</strong></span>
                    <span>Completed runs<strong>{benchmarkReport.completedRuns.toLocaleString()} / {benchmarkReport.totalRuns.toLocaleString()}</strong></span>
                    <span>Suite version<strong>{benchmarkReport.suiteVersion}</strong></span>
                    <span>Context length<strong>{benchmarkReport.contextTokens.toLocaleString()} tokens</strong></span>
                    <span>Configured CPU threads<strong>{benchmarkReport.cpuThreads===null||benchmarkReport.cpuThreads===0?"Automatic":benchmarkReport.cpuThreads+" threads"}</strong></span>
                    <span>Model file size<strong>{benchmarkReport.modelFileSizeBytes === null ? "Unavailable" : formatModelSize(benchmarkReport.modelFileSizeBytes)}</strong></span>
                    <span>Model fingerprint<strong>{benchmarkReport.modelSha256 || "Unavailable — comparison disabled for this report"}</strong></span><span>llama-server executable fingerprint<strong>{benchmarkReport.runtimeSha256 || "Unavailable — comparison disabled for this report"}</strong></span>
                    <span>GPU inventory<strong>{benchmarkReport.environment.gpu?.status=== "detected"?benchmarkReport.environment.gpu.adapters.map(adapter=>adapter.name).join(" · "):benchmarkReport.environment.gpu?.status||"Unavailable"}</strong></span><span>GPU memory budgets<strong>{benchmarkReport.environment.gpu?.adapters.map(adapter=>adapter.memoryBudget.local?formatModelSize(adapter.memoryBudget.local.budgetBytes)+" local budget":"Local budget unavailable").join(" · ")||"Unavailable"}</strong></span><span>Measured repetitions<strong>{benchmarkReport.options.measuredRunsPerCase} per case</strong></span>
                  </div>
                  {benchmarkReport.summaries.length === 0
                    ? <p className="settings-footnote">No measured samples were completed, so there are no case summaries yet.</p>
                    : benchmarkReport.summaries.map((summary) => <div key={summary.caseId} className="setup-check-results">
                      <strong>{summary.caseId.replace(/-/g, " ")}</strong>
                      <p>Generation duration: {formatBenchmarkMetric(summary.generationDurationMs, "ms")}</p>
                      <p>First content: {formatBenchmarkMetric(summary.firstContentLatencyMs, "ms")}</p>
                      <p>End-to-end output rate: {formatBenchmarkMetric(summary.endToEndOutputTokensPerSecondMilli, "tokens/s", 1000)}</p>
                      <p>Peak sampled resident memory: {summary.peakResidentBytes === null ? "Unavailable" : formatModelSize(summary.peakResidentBytes)}</p>
                      <p>Peak sampled virtual memory: {summary.peakVirtualBytes === null ? "Unavailable" : formatModelSize(summary.peakVirtualBytes)}</p>
                      <p className="settings-footnote">{summary.measuredRuns} measured runs · {summary.samplesWithoutTokenUsage} run(s) without tokenizer usage</p>
                    </div>)}
                  <p className="settings-footnote">Warm-ups are excluded from summaries. Output-token rate uses full wall-clock generation time, including prompt processing and first-content wait; it is not pure decode speed. Process memory is sampled and may miss short-lived peaks. Reports with measured results are saved to private local history.</p>
                </>}
              </div>
              {runtimeStatus.session && <div className="model-kv-estimate">
                <strong>Active local session</strong>
                <p className="settings-footnote">Details describe the model session currently managed by midSunday. The local executable path, model path, and process ID are not exposed here.</p>
                <div className="model-kv-grid">
                  <span>Model file size<strong>{runtimeStatus.session.modelFileSizeBytes === null ? "Unavailable" : formatModelSize(runtimeStatus.session.modelFileSizeBytes)}</strong></span>
                  <span>Context length<strong>{runtimeStatus.session.contextTokens.toLocaleString()} tokens</strong></span>
                  <span>CPU threads<strong>{runtimeStatus.session.cpuThreads === null ? "Automatic" : runtimeStatus.session.cpuThreads.toLocaleString()}</strong></span>
                  <span>Session uptime<strong>{formatDuration(runtimeStatus.session.uptimeSeconds)}</strong></span>
                </div>
                <p className="settings-footnote">Uptime starts when the local server first reports ready. File size is storage size, not a prediction of RAM or VRAM use.</p>
              </div>}
              {runtimeStatus.startupMemory && <div className="model-kv-estimate">
                <strong>Model startup · time and memory</strong>
                <p className="settings-footnote">Elapsed time from launching the managed llama-server process until its local server became ready.</p>
                <div className="model-kv-grid">
                  <span>Startup duration<strong>{(runtimeStatus.startupMemory.startupDurationMs / 1000).toFixed(1)} seconds</strong></span>
                  <span>Sample status<strong>{runtimeStatus.startupMemory.status}</strong></span>
                  <span>Initial resident<strong>{runtimeStatus.startupMemory.initialResidentBytes === null ? "Unavailable" : formatModelSize(runtimeStatus.startupMemory.initialResidentBytes)}</strong></span>
                  <span>Initial virtual<strong>{runtimeStatus.startupMemory.initialVirtualBytes === null ? "Unavailable" : formatModelSize(runtimeStatus.startupMemory.initialVirtualBytes)}</strong></span>
                  <span>Peak resident<strong>{runtimeStatus.startupMemory.peakResidentBytes === null ? "Unavailable" : formatModelSize(runtimeStatus.startupMemory.peakResidentBytes)}</strong></span>
                  <span>Peak virtual<strong>{runtimeStatus.startupMemory.peakVirtualBytes === null ? "Unavailable" : formatModelSize(runtimeStatus.startupMemory.peakVirtualBytes)}</strong></span>
                  <span>Resident growth<strong>{runtimeStatus.startupMemory.peakResidentGrowthBytes === null ? "Unavailable" : `${runtimeStatus.startupMemory.peakResidentGrowthBytes > 0 ? "+" : runtimeStatus.startupMemory.peakResidentGrowthBytes < 0 ? "−" : ""}${formatModelSize(Math.abs(runtimeStatus.startupMemory.peakResidentGrowthBytes))}`}</strong></span>
                  <span>Virtual growth<strong>{runtimeStatus.startupMemory.peakVirtualGrowthBytes === null ? "Unavailable" : `${runtimeStatus.startupMemory.peakVirtualGrowthBytes > 0 ? "+" : runtimeStatus.startupMemory.peakVirtualGrowthBytes < 0 ? "−" : ""}${formatModelSize(Math.abs(runtimeStatus.startupMemory.peakVirtualGrowthBytes))}`}</strong></span>
                  <span>Valid samples<strong>{runtimeStatus.startupMemory.sampleCount}</strong></span>
                  <span>Sampling interval<strong>{runtimeStatus.startupMemory.samplingIntervalMs} ms</strong></span>
                </div>
                <p className="settings-footnote">Captured: {new Date(runtimeStatus.startupMemory.capturedAtUnixSeconds * 1000).toLocaleString()}</p>
                <p className="settings-footnote">These are whole-process observations, not a pure model-load benchmark or model-only allocations. Short spikes between samples and GPU memory may be missed.</p>
              </div>}
              <div className="model-kv-estimate">
                <strong>Inference process memory</strong>
                <p className="settings-footnote">Measures only the llama-server process started by midSunday. Refresh while the engine is running for a point-in-time snapshot.</p>
                <div className="runtime-actions"><button className="secondary-action" type="button" onClick={() => void refreshRuntimeProcessMemory()} disabled={runtimeMemoryBusy || runtimeStatus.status !== "ready"}>{runtimeMemoryBusy ? "Measuring…" : "Refresh process memory"}</button></div>
                {runtimeProcessMemory && <div className="model-kv-grid">
                  <span>Status<strong>{runtimeProcessMemory.status}</strong></span>
                  <span>Resident memory<strong>{runtimeProcessMemory.residentBytes === null ? "Unavailable" : formatModelSize(runtimeProcessMemory.residentBytes)}</strong></span>
                  <span>Virtual memory<strong>{runtimeProcessMemory.virtualBytes === null ? "Unavailable" : formatModelSize(runtimeProcessMemory.virtualBytes)}</strong></span>
                </div>}
                {runtimeMemoryCheckedAt !== null && <p className="settings-footnote">Last checked: {new Date(runtimeMemoryCheckedAt).toLocaleString()}</p>}
                {generationMemoryReport && <div className="model-kv-estimate">
                  <strong>Last generation memory change</strong>
                  <p className="settings-footnote">Boundary samples taken immediately before and after the most recent successful response.</p>
                  <div className="model-kv-grid">
                    <span>Sample status<strong>{generationMemoryReport.status}</strong></span>
                    <span>Time to first content<strong>{generationMemoryReport.firstContentLatencyMs === null ? "Unavailable" : generationMemoryReport.firstContentLatencyMs + " ms"}</strong></span>
                    <span>Generation duration<strong>{generationMemoryReport.generationDurationMs + " ms"}</strong></span>
                    <span>Response characters<strong>{generationMemoryReport.responseCharacters.toLocaleString()}</strong></span>
                    <span>Prompt tokens<strong>{generationMemoryReport.promptTokens === null ? "Unavailable" : generationMemoryReport.promptTokens.toLocaleString()}</strong></span>
                    <span>Completion tokens<strong>{generationMemoryReport.completionTokens === null ? "Unavailable" : generationMemoryReport.completionTokens.toLocaleString()}</strong></span>
                    <span>Total tokens<strong>{generationMemoryReport.totalTokens === null ? "Unavailable" : generationMemoryReport.totalTokens.toLocaleString()}</strong></span>
                    <span>Observed output tokens/s<strong>{generationMemoryReport.observedOutputTokensPerSecondMilli === null ? "Unavailable" : (generationMemoryReport.observedOutputTokensPerSecondMilli / 1000).toFixed(1)}</strong></span>
                    <span>Resident before<strong>{generationMemoryReport.before.residentBytes === null ? "Unavailable" : formatModelSize(generationMemoryReport.before.residentBytes)}</strong></span>
                    <span>Resident after<strong>{generationMemoryReport.after.residentBytes === null ? "Unavailable" : formatModelSize(generationMemoryReport.after.residentBytes)}</strong></span>
                    <span>Resident change<strong>{generationMemoryReport.residentDeltaBytes === null ? "Unavailable" : `${generationMemoryReport.residentDeltaBytes > 0 ? "+" : generationMemoryReport.residentDeltaBytes < 0 ? "−" : ""}${formatModelSize(Math.abs(generationMemoryReport.residentDeltaBytes))}`}</strong></span>
                    <span>Virtual change<strong>{generationMemoryReport.virtualDeltaBytes === null ? "Unavailable" : `${generationMemoryReport.virtualDeltaBytes > 0 ? "+" : generationMemoryReport.virtualDeltaBytes < 0 ? "−" : ""}${formatModelSize(Math.abs(generationMemoryReport.virtualDeltaBytes))}`}</strong></span>
                  </div>
                  <div className="model-kv-grid">
                    <span>Peak resident<strong>{generationMemoryReport.peakResidentBytes === null ? "Unavailable" : formatModelSize(generationMemoryReport.peakResidentBytes)}</strong></span>
                    <span>Peak virtual<strong>{generationMemoryReport.peakVirtualBytes === null ? "Unavailable" : formatModelSize(generationMemoryReport.peakVirtualBytes)}</strong></span>
                    <span>Valid samples<strong>{generationMemoryReport.peakSampleCount}</strong></span>
                    <span>During generation<strong>{generationMemoryReport.samplesDuringGeneration}</strong></span>
                    <span>Peak status<strong>{generationMemoryReport.peakStatus}</strong></span>
                  </div>
                  <p className="settings-footnote">Captured: {new Date(generationMemoryReport.capturedAtUnixSeconds * 1000).toLocaleString()}</p>
                  <p className="settings-footnote">Prompt, completion and total token counts come from llama.cpp tokenizer usage metadata; older or incompatible server builds may omit them. Observed output tokens/s divides completion tokens by the full wall-clock stream duration, including prompt processing and first-content wait, so it is an end-to-end rate rather than pure decode throughput. First-content latency measures the time until the first non-whitespace streamed text. Response characters count Unicode scalar values. Generation duration covers the complete response stream. A positive memory delta means memory was higher at completion. Peak values are the maximum observed in the before/after readings and periodic samples every {generationMemoryReport.samplingIntervalMs} ms; brief spikes between samples can still be missed. This is process-wide memory, not model-only memory, and does not prove the generation caused every change.</p>
                </div>}
                <p className="settings-footnote">This is process-wide memory, not model-only memory. Virtual memory is not physical RAM use. GPU allocations are outside this snapshot; it does not prove accelerator use.</p>
              </div>
              <div className="path-field"><label htmlFor="server-path">llama-server executable</label><div className="path-input-row"><input id="server-path" value={executablePath} onChange={(event) => { setExecutablePath(event.target.value); invalidateLocalSetupCheck(); }} placeholder="Choose the llama-server file…" spellCheck={false} /><button type="button" className="browse-button" onClick={browseForExecutable}>Browse</button></div></div>
              <div className="path-field"><label htmlFor="model-path">GGUF model file</label><div className="path-input-row"><input id="model-path" value={modelPath} onChange={(event) => { setModelPath(event.target.value); invalidateLocalSetupCheck(); }} placeholder="Choose a .gguf model…" spellCheck={false} /><button type="button" className="browse-button" onClick={browseForModel}>Browse</button></div></div>
              <div className="path-field"><label htmlFor="context-tokens">Context length (tokens)</label><input id="context-tokens" type="number" min="512" max="32768" step="256" value={contextTokens} onChange={(event) => setContextTokens(event.target.value)} disabled={runtimeBusy || runtimeStatus.status === "ready"} /></div>
              <div className="path-field"><label htmlFor="cpu-threads">CPU threads (blank = automatic)</label><input id="cpu-threads" type="number" min="1" max="256" step="1" value={cpuThreads} onChange={(event) => setCpuThreads(event.target.value)} placeholder="Automatic" disabled={runtimeBusy || runtimeStatus.status === "ready"} /></div>
              <div className="model-kv-estimate">
                <strong>Response generation</strong>
                <p className="settings-footnote">Choose how long and how creatively the local model responds. These settings are saved on this device and used for new replies.</p>
                <div className="path-field"><label htmlFor="max-response-tokens">Maximum response length (16–4,096 tokens)</label><input id="max-response-tokens" type="number" min="16" max="4096" step="16" value={maxTokens} onChange={(event) => setMaxTokens(event.target.value)} /></div>
                <div className="path-field"><label htmlFor="response-temperature">Temperature (0–2 · lower is more focused)</label><input id="response-temperature" type="number" min="0" max="2" step="0.05" value={temperature} onChange={(event) => setTemperature(event.target.value)} /></div>
                <div className="path-field"><label htmlFor="response-top-p">Top-p (greater than 0 to 1)</label><input id="response-top-p" type="number" min="0.01" max="1" step="0.01" value={topP} onChange={(event) => setTopP(event.target.value)} /></div>
                <div className="runtime-actions">
                  <button className="secondary-action" type="button" onClick={() => { setMaxTokens("512"); setTemperature("0.7"); setTopP("0.9"); }}>Balanced defaults</button>
                  <button className="secondary-action" type="button" onClick={() => { setMaxTokens("1024"); setTemperature("0.95"); setTopP("0.95"); }}>Creative preset</button>
                  <button className="secondary-action" type="button" onClick={() => { setMaxTokens("512"); setTemperature("0.2"); setTopP("0.85"); }}>Focused preset</button>
                </div>
                <p className="settings-footnote">Presets are starting points, not quality guarantees. The selected model and its training still determine output quality.</p>
                <div className="runtime-actions"><button className="primary-action" type="button" onClick={() => void saveEngineSettings()}>Save response settings</button></div>
                {engineSettingsNotice && <p className="memory-notice" role="status">{engineSettingsNotice}</p>}
              </div>
              <div className="runtime-actions"><button className="secondary-action" type="button" onClick={() => void checkLocalSetup()} disabled={localSetupBusy}>{localSetupBusy ? "Checking files…" : "Check setup files"}</button><button className="primary-action" onClick={startLocalRuntime} disabled={runtimeBusy || benchmarkBusy || runtimeStatus.status === "ready"}>{runtimeBusy ? "Please wait…" : "Start local engine"}</button><button className="secondary-action" onClick={stopLocalRuntime} disabled={runtimeBusy || benchmarkBusy || runtimeStatus.status === "notInstalled" || runtimeStatus.status === "stopped"}>Stop engine</button></div>
              {localSetupReadiness && <div className="setup-check-results" role="status"><strong>Local file check</strong><p><span>Server: {localSetupReadiness.executable.status.replace(/_/g, " ")}</span> · {localSetupReadiness.executable.detail}</p><p><span>Model: {localSetupReadiness.model.status.replace(/_/g, " ")}</span> · {localSetupReadiness.model.detail}</p><small>These checks inspect local file metadata and the GGUF header only. They do not launch the server, test model compatibility, or replace the SHA-256 integrity check performed before engine startup.</small></div>}
              {runtimeError && <p className="runtime-error" role="alert">{runtimeError}</p>}
              <p className="settings-footnote">Before starting, midSunday checks the GGUF file header. If the file is registered, its saved size and SHA-256 fingerprint are also rechecked. The engine listens only on this device (127.0.0.1).</p>
            </section>
            <section id="model-library-settings" tabIndex={-1} className="settings-section">
              <div className="settings-section-title"><div><h2>Local model library</h2><p>Register GGUF files already on this device. midSunday records their details and SHA-256 fingerprint without copying or downloading them.</p></div><span className="settings-symbol">▧</span></div>
              <div className="path-field"><label htmlFor="model-display-name">Model name</label><input id="model-display-name" value={modelDisplayName} onChange={(event) => setModelDisplayName(event.target.value)} placeholder="e.g. My local assistant" maxLength={120} /></div>
              <div className="path-field"><label htmlFor="model-source">Source (optional)</label><input id="model-source" value={modelSource} onChange={(event) => setModelSource(event.target.value)} placeholder="Where did you get this model?" maxLength={512} /></div>
              <div className="path-field"><label htmlFor="model-license">Licence (optional)</label><input id="model-license" value={modelLicense} onChange={(event) => setModelLicense(event.target.value)} placeholder="Record the model's licence" maxLength={512} /></div>
              <div className="runtime-actions"><button className="secondary-action" type="button" onClick={registerLocalModel} disabled={modelCatalogBusy || !modelPath.trim()}>{modelCatalogBusy ? "Fingerprinting model…" : "Add selected GGUF to library"}</button></div>
              {localModels.length === 0 ? <p className="settings-footnote">No models registered yet. Browse for an existing GGUF file above, then add it here.</p> : <>
                <div className="runtime-actions"><button className="secondary-action" type="button" onClick={() => void auditLocalModelLibrary()} disabled={modelAuditBusy || verifyingModelId !== null}>{modelAuditBusy ? "Auditing model files…" : "Audit all registered models"}</button><span className="settings-footnote">Re-checks each saved file's GGUF header, size, and SHA-256 fingerprint. Large model files can take time; this does not modify or delete them.</span></div>
                {modelAuditReport && <div className="model-kv-estimate" role="status" aria-live="polite"><strong>Library audit complete</strong><div className="model-kv-grid"><span>Registered models<strong>{modelAuditReport.total}</strong></span><span>Verified<strong>{modelAuditReport.verified}</strong></span><span>Need attention<strong>{modelAuditReport.attention}</strong></span></div><p className="settings-footnote">A model marked for attention may have moved, changed, or become unreadable. The audit never repairs files or changes catalogue records.</p></div>}
                <div className="model-library-list">{localModels.map((model) => <div className="setting-row" key={model.id}><div><strong>{model.displayName}</strong><p>{formatModelSize(model.sizeBytes)} · SHA-256: {model.sha256.slice(0, 16)}…</p><p>{model.source || "Source not recorded"} · {model.license || "Licence not recorded"}</p><p className="model-path-text">{model.filePath}</p>{modelVerifications[model.id] && <p className={modelVerifications[model.id].valid ? "model-verify-good" : "model-verify-bad"}>{modelVerifications[model.id].status}: {modelVerifications[model.id].detail}</p>}</div>{modelMetadata[model.id] && <div className="model-metadata-panel"><strong>GGUF metadata · read-only inspection</strong><div className="model-metadata-grid"><span>Architecture<strong>{modelMetadata[model.id].architecture ?? "Not provided"}</strong></span><span>Quantisation<strong>{modelMetadata[model.id].fileTypeDescription ?? (modelMetadata[model.id].fileTypeCode === null ? "Not provided" : "File type " + modelMetadata[model.id].fileTypeCode)}</strong></span><span>Parameters<strong>{modelMetadata[model.id].parameterCount?.toLocaleString() ?? "Not provided"}</strong></span><span>Context length<strong>{modelMetadata[model.id].contextLength === null ? "Not provided" : modelMetadata[model.id].contextLength?.toLocaleString() + " tokens"}</strong></span><span>Layers / blocks<strong>{modelMetadata[model.id].blockCount ?? "Not provided"}</strong></span><span>Embedding length<strong>{modelMetadata[model.id].embeddingLength ?? "Not provided"}</strong></span><span>Attention heads<strong>{modelMetadata[model.id].attentionHeadCount ?? "Not provided"}</strong></span><span>KV heads<strong>{modelMetadata[model.id].attentionKvHeadCount ?? "Not provided"}</strong></span><span>Key / value head length<strong>{modelMetadata[model.id].attentionKeyLength ?? "Not provided"} / {modelMetadata[model.id].attentionValueLength ?? "Not provided"}</strong></span><span>RoPE dimensions<strong>{modelMetadata[model.id].ropeDimensionCount ?? "Not provided"}</strong></span><span>Experts<strong>{modelMetadata[model.id].expertCount ?? "Not provided"} / {modelMetadata[model.id].expertUsedCount ?? "Not provided"} used</strong></span><span>Quantisation version<strong>{modelMetadata[model.id].quantizationVersion ?? "Not provided"}</strong></span><span>GGUF alignment<strong>{modelMetadata[model.id].alignment ?? "Default / not provided"}</strong></span><span>Tensor count<strong>{modelMetadata[model.id].tensorCount.toLocaleString()}</strong></span></div><p>{modelMetadata[model.id].modelName ?? "No model display name is embedded in this file"} · GGUF v{modelMetadata[model.id].formatVersion} · {modelMetadata[model.id].metadataEntryCount} metadata entries</p><p className="settings-footnote">Metadata is supplied by the model file and is not a compatibility or safety guarantee. Missing fields are shown as unavailable.</p></div>}{modelKvCacheEstimates[model.id] && <div className="model-kv-estimate"><strong>Estimated KV cache · {modelKvCacheEstimates[model.id].contextTokens.toLocaleString()} tokens</strong>{modelKvCacheEstimates[model.id].status === "estimated" ? <div className="model-kv-grid"><span>Key cache<strong>{formatModelSize(modelKvCacheEstimates[model.id].keyCacheBytes ?? 0)}</strong></span><span>Value cache<strong>{formatModelSize(modelKvCacheEstimates[model.id].valueCacheBytes ?? 0)}</strong></span><span>Total estimate<strong>{formatModelSize(modelKvCacheEstimates[model.id].totalBytes ?? 0)}</strong></span></div> : <p className="settings-footnote">Not enough architecture metadata is available to calculate this estimate. No missing dimensions were guessed.</p>}<p className="settings-footnote">Context metadata · {modelKvCacheEstimates[model.id].contextLimitStatus.replace(/_/g, " ")} — {modelKvCacheEstimates[model.id].contextLimitNote}</p><p className="settings-footnote">{modelKvCacheEstimates[model.id].assumptions}</p></div>}{modelMemoryEvidence[model.id] && <div className={"model-memory-evidence model-memory-evidence-" + modelMemoryEvidence[model.id].status}><strong>Host-memory evidence · {modelMemoryEvidence[model.id].status.replace(/_/g, " ")}</strong><div className="model-metadata-grid"><span>Available system RAM<strong>{formatModelSize(modelMemoryEvidence[model.id].availableSystemMemoryBytes)}</strong></span><span>Estimated KV cache<strong>{modelMemoryEvidence[model.id].kvCacheEstimateBytes === null ? "Unavailable" : formatModelSize(modelMemoryEvidence[model.id].kvCacheEstimateBytes ?? 0)}</strong></span><span>Known model components (tensor payload + KV)<strong>{modelMemoryEvidence[model.id].knownModelMemoryComponentsBytes === null ? "Unavailable" : formatModelSize(modelMemoryEvidence[model.id].knownModelMemoryComponentsBytes ?? 0)}</strong></span><span>Known components / available RAM<strong>{modelMemoryEvidence[model.id].knownModelMemoryComponentsPercentOfAvailableRam === null ? "Unavailable" : (modelMemoryEvidence[model.id].knownModelMemoryComponentsPercentOfAvailableRam?.toFixed(1) ?? "Unavailable") + "%"}</strong></span><span>Components assessment<strong>{modelMemoryEvidence[model.id].knownModelMemoryComponentsStatus.replace(/_/g, " ")}</strong></span><span>KV cache / available RAM<strong>{modelMemoryEvidence[model.id].kvCachePercentOfAvailableMemory === null ? "Unavailable" : (modelMemoryEvidence[model.id].kvCachePercentOfAvailableMemory?.toFixed(1) ?? "Unavailable") + (modelMemoryEvidence[model.id].kvCachePercentOfAvailableMemory === null ? "" : "%")}</strong></span><span>Tensor analysis<strong>{modelMemoryEvidence[model.id].tensorAnalysisStatus} · {modelMemoryEvidence[model.id].unknownSizeTensorCount} unknown-size</strong></span><span>Known tensor payload<strong>{formatModelSize(modelMemoryEvidence[model.id].knownTensorPayloadBytes)}</strong></span><span>Model file size<strong>{formatModelSize(modelMemoryEvidence[model.id].modelFileSizeBytes)}</strong></span><span>GGUF-reported context<strong>{modelMemoryEvidence[model.id].reportedContextLength?.toLocaleString() ?? "Not provided"}</strong></span></div><div className="model-metadata-grid"><span>GPU inventory<strong>{modelMemoryEvidence[model.id].gpuMemoryContext.inventoryStatus.replace(/_/g, " ")} · {modelMemoryEvidence[model.id].gpuMemoryContext.physicalAdapterCount} physical</strong></span><span>GPU reservation headroom<strong>{modelMemoryEvidence[model.id].gpuMemoryContext.headroomStatus.replace(/_/g, " ")} · {modelMemoryEvidence[model.id].gpuMemoryContext.adaptersWithLocalBudget}/{modelMemoryEvidence[model.id].gpuMemoryContext.physicalAdapterCount} budgeted</strong></span><span>GPU headroom bands<strong>{modelMemoryEvidence[model.id].gpuMemoryContext.adaptersWithCriticalHeadroom} critical · {modelMemoryEvidence[model.id].gpuMemoryContext.adaptersWithConstrainedHeadroom} constrained · {modelMemoryEvidence[model.id].gpuMemoryContext.adaptersWithReportedHeadroom} more headroom</strong></span>{modelMemoryEvidence[model.id].gpuMemoryContext.lowestAvailableForReservationBytes !== null && <span>Lowest GPU reservation headroom<strong>{formatModelSize(modelMemoryEvidence[model.id].gpuMemoryContext.lowestAvailableForReservationBytes ?? 0)} · {modelMemoryEvidence[model.id].gpuMemoryContext.lowestHeadroomPercent}%</strong></span>}</div><div className={"model-resource-advisory model-resource-advisory-" + modelMemoryEvidence[model.id].resourceAdvisory.level}><strong>{modelMemoryEvidence[model.id].resourceAdvisory.title}</strong><p>{modelMemoryEvidence[model.id].resourceAdvisory.guidance}</p></div><p>{modelMemoryEvidence[model.id].explanation}</p><p>{modelMemoryEvidence[model.id].knownModelMemoryComponentsExplanation}</p><p className="settings-footnote">Context metadata · {modelMemoryEvidence[model.id].contextLimitStatus.replace(/_/g, " ")} — {modelMemoryEvidence[model.id].contextLimitNote}</p><p className="settings-footnote">{modelMemoryEvidence[model.id].limitations}</p></div>}{modelTensorAnalyses[model.id] && <div className="model-metadata-panel"><strong>Tensor storage analysis · read-only</strong><div className="model-metadata-grid"><span>Status<strong>{modelTensorAnalyses[model.id].status}</strong></span><span>Known tensor payload<strong>{formatModelSize(modelTensorAnalyses[model.id].knownPayloadBytes)}</strong></span><span>Declared tensor elements<strong>{modelTensorAnalyses[model.id].tensorElementCount.toLocaleString()}</strong></span><span>GGUF parameter count<strong>{modelTensorAnalyses[model.id].reportedParameterCount?.toLocaleString() ?? "Not provided"}</strong></span><span>Parameter-count comparison<strong>{modelTensorAnalyses[model.id].parameterCountStatus.replace(/_/g, " ")}</strong></span><span>Analysed tensors<strong>{modelTensorAnalyses[model.id].analysedTensorCount.toLocaleString()} / {modelTensorAnalyses[model.id].tensorCount.toLocaleString()}</strong></span><span>Unknown-size tensors<strong>{modelTensorAnalyses[model.id].unknownSizeTensorCount.toLocaleString()}</strong></span><span>Tensor data starts<strong>{modelTensorAnalyses[model.id].dataStartOffset.toLocaleString()} bytes</strong></span><span>Alignment<strong>{modelTensorAnalyses[model.id].alignment} bytes</strong></span></div><div className="model-metadata-grid">{modelTensorAnalyses[model.id].types.map((item) => <span key={item.typeCode}>{item.typeName} (type {item.typeCode})<strong>{item.tensorCount.toLocaleString()} tensors · {formatModelSize(item.knownPayloadBytes)}{item.unknownSizeTensorCount ? ` · ${item.unknownSizeTensorCount} unknown` : ""}</strong></span>)}</div><p className="settings-footnote">{modelTensorAnalyses[model.id].note}</p></div>}<div className="model-library-actions"><button className="secondary-action" type="button" onClick={() => void inspectLocalModel(model)} disabled={inspectingModelId !== null}>{inspectingModelId === model.id ? "Inspecting…" : "Inspect metadata"}</button><button className="secondary-action" type="button" onClick={() => void analyseLocalModelTensors(model)} disabled={analysingTensorModelId !== null}>{analysingTensorModelId === model.id ? "Analysing tensors…" : "Analyse tensor storage"}</button><button className="secondary-action" type="button" onClick={() => void estimateLocalModelKvCache(model)} disabled={estimatingKvCacheModelId !== null}>{estimatingKvCacheModelId === model.id ? "Estimating…" : "Estimate KV cache"}</button><button className="secondary-action" type="button" onClick={() => void assessLocalModelMemory(model)} disabled={assessingMemoryModelId !== null}>{assessingMemoryModelId === model.id ? "Checking memory…" : "Check memory evidence"}</button><button className="secondary-action" type="button" onClick={() => void verifyLocalModel(model)} disabled={verifyingModelId !== null}>{verifyingModelId === model.id ? "Verifying…" : "Verify file"}</button><button className="secondary-action" type="button" onClick={() => { setModelPath(model.filePath); invalidateLocalSetupCheck(); setModelDisplayName(model.displayName); setModelSource(model.source); setModelLicense(model.license); }}>Use model</button><button className="danger-action" type="button" onClick={() => void removeLocalModel(model)}>Remove</button></div></div>)}</div></>}
              <p className="settings-footnote">Removing an entry only removes its catalogue record. It never deletes the original model file. Always check the model's licence before redistribution or commercial use.</p>
            </section>
            <section id="speech-model-manager-settings" tabIndex={-1} className="settings-section">
               <div className="settings-section-title"><div><h2>Speech Model Manager</h2><p>Manage local Whisper speech-recognition models separately from GGUF models used by your chat engine.</p></div><span className="settings-symbol">♫</span></div>
               <p className="settings-footnote">Downloads are optional and start only after you choose a model and confirm. Before a download or import, midSunday checks free space on the actual destination drive and reserves an additional 64 MiB safety margin. Files are downloaded from a pinned upstream revision, checked against a published SHA-256 fingerprint, and stored locally. Once installed, speech recognition can work offline. Installing a model never enables microphone access or any voice mode.</p>
               <div className="setting-row"><div><strong>Speech-model storage folder</strong><p className="model-path-text">{speechModelCatalog?.storageDirectory ?? "Loading local storage location…"}</p><p>Changing this folder affects future downloads and imports. Existing models are not moved.</p></div><button className="secondary-action" type="button" onClick={() => void chooseSpeechModelStorageDirectory()} disabled={speechModelBusy}>Choose folder</button></div>
               <div className="model-kv-estimate"><strong>Device-aware starting guidance</strong><p>{!hardwareSnapshot ? "Hardware information is not available yet. Tiny is the lightest starting point; Base is a middle option; Small is the larger, more resource-intensive choice." : hardwareSnapshot.totalMemoryBytes <= 6 * 1024 ** 3 ? "This device has a constrained total-RAM profile. Tiny is the cautious first model to try; Base and Small remain selectable, but may increase memory pressure." : hardwareSnapshot.totalMemoryBytes <= 12 * 1024 ** 3 ? "This device has a moderate total-RAM profile. Tiny or Base are sensible starting points; try Small only if performance and memory headroom are comfortable." : "This device reports more total RAM headroom. Base is a balanced starting point, while Small is available if you prefer to test a larger model."}</p><p className="settings-footnote">Detected total RAM: {hardwareSnapshot ? formatModelSize(hardwareSnapshot.totalMemoryBytes) : "Unavailable"}. This is advisory guidance, not a benchmark or guaranteed minimum. Actual speed and memory use depend on the CPU, current workload, language and recording.</p></div>
               <div className="memory-list-heading"><strong>Available multilingual models</strong></div>
               <div className="model-library-list">{speechModelCatalog?.availableModels.map((model) => {
                 const installed = speechModelCatalog.models.some((item) => item.id === model.id);
                 return <div className="setting-row" key={model.id}><div><strong>{model.displayName}</strong><p>{formatModelSize(model.sizeBytes)} download · {model.resourceTier} · {model.license}</p><p>{model.description}</p><p className="settings-footnote">Languages: {model.languages}</p><p className="settings-footnote">Pinned source: {model.source} · revision {model.sourceRevision.slice(0, 12)}…</p></div><button className={installed ? "secondary-action" : "primary-action"} type="button" onClick={() => void downloadSpeechModel(model)} disabled={speechModelBusy || installed || speechModelDownloadStatus?.status === "downloading" || speechModelDownloadStatus?.status === "cancelling"}>{installed ? "Installed" : speechModelDownloadStatus?.status === "failed" && speechModelDownloadStatus.modelId === model.id ? "Retry download" : "Download model"}</button></div>;
               }) ?? <p className="settings-footnote">Loading the approved speech-model catalogue…</p>}</div>
               {speechModelDownloadStatus && ["downloading", "cancelling"].includes(speechModelDownloadStatus.status) && <div className="model-kv-estimate" role="status" aria-live="polite"><strong>{speechModelDownloadStatus.status === "cancelling" ? "Cancelling download…" : "Downloading speech model…"}</strong><p>{speechModelDownloadStatus.detail}</p><progress value={speechModelDownloadStatus.percent} max={100} style={{ width: "100%" }} /><p className="settings-footnote">{speechModelDownloadStatus.percent}% · {formatModelSize(speechModelDownloadStatus.downloadedBytes)} of {formatModelSize(speechModelDownloadStatus.totalBytes)}</p><button className="danger-action" type="button" onClick={() => void cancelSpeechModelDownload()}>Cancel download</button></div>}
               <div className="runtime-actions"><button className="secondary-action" type="button" onClick={() => void importSpeechModel()} disabled={speechModelBusy || speechModelDownloadStatus?.status === "downloading"}>Import existing model file</button><span className="settings-footnote">Import copies a .bin or .ggml file into the selected folder after a free-space check. Its fingerprint is recorded, but imported files are not automatically trusted as compatible Whisper models.</span></div>
               <div className="memory-list-heading"><strong>Installed speech models</strong></div>
               {!speechModelCatalog || speechModelCatalog.models.length === 0 ? <p className="settings-footnote">No speech models are installed. You can keep using midSunday without downloading one, or import a compatible model you already have.</p> : <div className="model-library-list">{speechModelCatalog.models.map((model) => <div className="setting-row" key={model.id}><div><strong>{model.displayName}{speechModelCatalog.selectedModelId === model.id ? " · Selected" : ""}</strong><p>{formatModelSize(model.sizeBytes)} · {model.origin} · {model.license}</p><p>{model.source || "Source not recorded"}</p><p className="model-path-text">{model.filePath}</p>{speechModelVerifications[model.id] && <p className={speechModelVerifications[model.id].valid ? "model-verify-good" : "model-verify-bad"}>{speechModelVerifications[model.id].status}: {speechModelVerifications[model.id].detail}</p>}</div><div className="model-library-actions"><button className="secondary-action" type="button" onClick={() => void selectSpeechModel(model.id)} disabled={speechModelBusy || speechModelCatalog.selectedModelId === model.id}>Use for speech recognition</button><button className="secondary-action" type="button" onClick={() => void verifySpeechModel(model)} disabled={speechModelBusy}>Verify file</button><button className="danger-action" type="button" onClick={() => void removeSpeechModel(model)} disabled={speechModelBusy}>Delete model</button></div></div>)}</div>}
               {speechModelCatalog?.selectedModelId && <div className="runtime-actions"><button className="secondary-action" type="button" onClick={() => void selectSpeechModel(null)} disabled={speechModelBusy}>Clear selected model</button><span className="settings-footnote">The selected model is saved locally as the default for the native transcription command.</span></div>}
               {speechModelNotice && <p className="memory-notice" role="status">{speechModelNotice}</p>}
               <p className="settings-footnote">Whisper Tiny, Base and Small multilingual files are offered here. Urdu is supported by the multilingual model family, but Pakistani Urdu accuracy has not yet been benchmarked. Model-file size is not the same as runtime RAM use. No speech model, audio or transcript is sent to a cloud service by this manager.</p>
             </section>
             <section className="settings-section"><div className="settings-section-title"><div><h2>Conversation data</h2><p>Your chat history stays in the local app database. Export a portable copy or clear it from this device.</p></div><span className="settings-symbol">▤</span></div>
              <div className="setting-row"><div><strong>Export conversation history</strong><p>Save all conversations and messages as a versioned JSON file. This export does not include future personal memories or model files.</p></div><button className="secondary-action" type="button" onClick={() => void exportConversations()}>Export JSON</button></div>
              <div className="setting-row"><div><strong>Import conversation backup</strong><p>Merge a versioned JSON backup into this device. Existing chats are never overwritten; exact duplicates are skipped.</p></div><><input ref={importFileRef} className="visually-hidden-file" type="file" accept=".json,application/json" onChange={(event) => void importConversations(event)} /><button className="secondary-action" type="button" onClick={() => importFileRef.current?.click()} disabled={importBusy || isGenerating}>{importBusy ? "Importing…" : "Import JSON"}</button></></div>
              <div className="setting-row"><div><strong>Clear all conversation history</strong><p>Delete every saved conversation and its messages. This does not affect separate memory data.</p></div><button className="danger-action" type="button" onClick={() => void clearAllConversations()} disabled={isGenerating}>Clear history</button></div>
            </section>
            <section className="settings-section"><div className="settings-section-title"><div><h2>Awareness</h2><p>Choose whether future versions may learn from activity inside midSunday. Every source has its own control.</p></div><span className="settings-symbol">◎</span></div>
              <div className="setting-row"><div><strong>Enable Awareness</strong><p>Master switch. Turn this off to pause Awareness use and all automatic learning without deleting saved information.</p></div><button className={awarenessSettings.enabled ? "toggle on" : "toggle"} type="button" role="switch" aria-checked={awarenessSettings.enabled} disabled={awarenessBusy} onClick={() => void toggleAwarenessSetting("enabled")}><i /></button></div>
              <div className="setting-row"><div><strong>Global Awareness shortcut</strong><p>Press this shortcut anywhere on your desktop to start or stop Awareness. The master microphone privacy gate and Awareness permission are still required.</p></div><select aria-label="Global Awareness shortcut" value={awarenessShortcut} onChange={(event) => setAwarenessShortcut(normalizeAwarenessShortcutId(event.target.value))}>{AWARENESS_SHORTCUT_CHOICES.map((choice) => <option key={choice.id} value={choice.id}>{choice.label}</option>)}</select></div>
              <p className="settings-footnote" role="status" aria-live="polite">{awarenessShortcutNotice || "Registering the global Awareness shortcut…"}</p>
              <div className="setting-row"><div><strong>Use approved Awareness in chat</strong><p>When enabled, midSunday searches your approved local Awareness items and includes only a small, relevant selection in the local model prompt. This is separate from permission to learn new information.</p></div><button className={awarenessSettings.useInChat ? "toggle on" : "toggle"} type="button" role="switch" aria-checked={awarenessSettings.useInChat} disabled={!awarenessSettings.enabled || awarenessBusy} onClick={() => void toggleAwarenessSetting("useInChat")}><i /></button></div>
              <div className="setting-row"><div><strong>Learn from conversations</strong><p>Allow future Awareness learning from conversations inside midSunday. Private data and credentials must be filtered out.</p></div><button className={awarenessSettings.learnConversations ? "toggle on" : "toggle"} type="button" role="switch" aria-checked={awarenessSettings.learnConversations} disabled={!awarenessSettings.enabled || awarenessBusy} onClick={() => void toggleAwarenessSetting("learnConversations")}><i /></button></div>
              <div className="setting-row"><div><strong>Learn from in-app searches</strong><p>Allow future Awareness learning from searches performed inside midSunday. This does not monitor browser or other-app activity.</p></div><button className={awarenessSettings.learnSearches ? "toggle on" : "toggle"} type="button" role="switch" aria-checked={awarenessSettings.learnSearches} disabled={!awarenessSettings.enabled || awarenessBusy} onClick={() => void toggleAwarenessSetting("learnSearches")}><i /></button></div>
              <div className="awareness-history">
                <div className="memory-list-heading"><strong>Categories excluded from automatic learning</strong></div>
                <p className="settings-footnote">Switch on any category you do not want automatic learning to save. These exclusions are enforced by the local Rust storage layer. They do not prevent you from deliberately adding or editing an item yourself.</p>
                {AWARENESS_CATEGORIES.map((category) => {
                  const excluded = awarenessSettings.excludedCategories.includes(category);
                  return <div className="setting-row" key={category}><div><strong>{category[0].toUpperCase() + category.slice(1)}</strong><p>{excluded ? "Excluded from automatic learning." : "Eligible only when Awareness and an approved source are enabled."}</p></div><button className={excluded ? "toggle on" : "toggle"} type="button" role="switch" aria-checked={excluded} disabled={awarenessBusy} onClick={() => void toggleAwarenessCategoryExclusion(category)}><i /></button></div>;
                })}
              </div>
              <p className="settings-footnote">Important: all learning switches start OFF. Analysis happens only after you press the button for an open conversation and uses the active local model. Passwords, authentication secrets, payment credentials, private identifiers, private messages, and other sensitive data must never be stored here.</p>
              <div className="awareness-history">
                <div className="memory-list-heading"><strong>Learning review ({awarenessSuggestions.length})</strong></div>
                <p className="settings-footnote">Suggestions are not permanent memories. Analyse only the conversation you choose, using the active local model. No background analysis or cloud transfer occurs. Review every suggestion before approval; rejecting one blocks matching information from future learning.</p>
                <div className="awareness-create-row"><button className="primary-action" type="button" onClick={() => void analyzeCurrentConversation()} disabled={awarenessBusy || isGenerating || activeConversationId === null || runtimeStatus.status !== "ready" || !awarenessSettings.enabled || !awarenessSettings.learnConversations}>{awarenessBusy ? "Working…" : "Analyse current conversation locally"}</button><small>{activeConversationId === null ? "Open a conversation first." : runtimeStatus.status !== "ready" ? "Start the local model first." : !awarenessSettings.enabled || !awarenessSettings.learnConversations ? "Enable Awareness and conversation learning first." : "Uses only the currently open conversation."}</small></div>
                {awarenessSuggestions.length === 0 ? <p className="settings-footnote">No suggestions waiting for review.</p> : awarenessSuggestions.map((suggestion) => <div className="memory-item" key={suggestion.id}><div className="awareness-item-copy"><p>{suggestion.content}</p><small>{suggestion.category} · {suggestion.sourceType} · {suggestion.knowledgeType} · Confidence {Math.round(suggestion.confidence * 100)}%</small></div><div>{suggestion.sourceType === "conversation" && suggestion.sourceRecordId !== null && <button className="secondary-action" type="button" onClick={() => void viewAwarenessSource(suggestion)} disabled={awarenessBusy}>View source</button>}<button className="primary-action" type="button" onClick={() => void approveAwarenessSuggestion(suggestion)} disabled={awarenessBusy || !awarenessSettings.enabled}>Approve</button><button className="danger-action" type="button" onClick={() => void rejectAwarenessSuggestion(suggestion)} disabled={awarenessBusy}>Reject</button></div></div>)}{awarenessSourceMessage && <div className="awareness-history"><div className="memory-list-heading"><strong>Source evidence · User message #{awarenessSourceMessage.id}</strong><button className="secondary-action" type="button" onClick={() => { setAwarenessSourceMessage(null); setAwarenessSourceItemId(null); }}>Close</button></div><p>{awarenessSourceMessage.content}</p><small>{new Date(awarenessSourceMessage.createdAt * 1000).toLocaleString()} · Read-only local conversation evidence</small>{awarenessSourceItemId !== null && <div className="awareness-create-row"><small>Removing the saved fact will not delete or edit this original conversation message.</small><button className="danger-action" type="button" onClick={() => void deleteAwarenessItemFromSourceEvidence()} disabled={awarenessBusy}>Delete saved fact &amp; block relearning</button></div>}</div>}
              </div>
              <div className="awareness-manager">
                <div className="path-field"><label htmlFor="new-awareness-item">Add something you want midSunday to know</label><textarea id="new-awareness-item" value={awarenessDraft} onChange={(event) => setAwarenessDraft(event.target.value)} maxLength={2000} rows={3} placeholder="Example: I enjoy learning about technology and anime." /><small>{awarenessDraft.length.toLocaleString()} / 2,000 characters · Only this deliberate entry is saved.</small></div>
                <div className="awareness-create-row"><label htmlFor="awareness-category">Category</label><select id="awareness-category" value={awarenessCategory} onChange={(event) => setAwarenessCategory(event.target.value)}>{AWARENESS_CATEGORIES.map((category) => <option key={category} value={category}>{category[0].toUpperCase() + category.slice(1)}</option>)}</select><button className="primary-action" type="button" onClick={() => void addAwarenessItem()} disabled={awarenessBusy || !awarenessDraft.trim()}>{awarenessBusy ? "Saving…" : "Add item"}</button></div>
                <div className="memory-list-heading"><strong>Awareness items ({awarenessItems.length})</strong><div><button className="secondary-action" type="button" onClick={() => void exportAwarenessItems()} disabled={awarenessItems.length === 0}>Export JSON</button><button className="danger-action" type="button" onClick={() => void clearAwarenessItems()} disabled={awarenessBusy || awarenessItems.length === 0}>Clear all</button></div></div>
                {awarenessItems.length === 0 ? <p className="settings-footnote">Nothing saved here yet. Add only non-sensitive details you want midSunday to remember.</p> : awarenessItems.map((item) => <div className="memory-item" key={item.id}>{awarenessEditingId === item.id ? <div className="memory-edit"><textarea value={awarenessEditDraft} onChange={(event) => setAwarenessEditDraft(event.target.value)} maxLength={2000} rows={3} /><select value={awarenessEditCategory} onChange={(event) => setAwarenessEditCategory(event.target.value)}>{AWARENESS_CATEGORIES.map((category) => <option key={category} value={category}>{category[0].toUpperCase() + category.slice(1)}</option>)}</select><div><button className="primary-action" type="button" onClick={() => void saveAwarenessEdit()} disabled={awarenessBusy || !awarenessEditDraft.trim()}>Save changes</button><button className="secondary-action" type="button" onClick={() => setAwarenessEditingId(null)}>Cancel</button></div></div> : <><div className="awareness-item-copy"><p>{item.content}</p><small>{item.category} · {item.sourceType === "user_entered" ? "Source: Added manually by you" : item.sourceRecordId ? `Source: ${item.sourceType} #${item.sourceRecordId}` : `Source: ${item.sourceType}`} · {item.knowledgeType} · Confidence {Math.round(item.confidence * 100)}%</small></div><div>{item.sourceType === "conversation" && item.sourceRecordId !== null && <button className="secondary-action" type="button" onClick={() => void viewSavedAwarenessSource(item)} disabled={awarenessBusy}>View source</button>}<button className="secondary-action" type="button" onClick={() => { setAwarenessEditingId(item.id); setAwarenessEditDraft(item.content); setAwarenessEditCategory(item.category); }}>Edit</button><button className="danger-action" type="button" onClick={() => void deleteAwarenessItem(item)} disabled={awarenessBusy}>Delete</button></div></>}</div>)}
                <div className="awareness-history">
                  <div className="memory-list-heading"><strong>Relearning exclusions ({awarenessSuppressions.length})</strong><button className="danger-action" type="button" onClick={() => void clearAwarenessSuppressions()} disabled={awarenessBusy || awarenessSuppressions.length === 0}>Clear exclusions</button></div>
                  <p className="settings-footnote">When you delete or replace an item, midSunday keeps a one-way content fingerprint plus category, source type, and date—not the original text. Future automatic learning must check these exclusions first. Deliberate entries you add yourself are still allowed.</p>
                  {awarenessSuppressions.length === 0 ? <p className="settings-footnote">No relearning exclusions yet.</p> : awarenessSuppressions.map((entry, index) => <div className="awareness-history-entry" key={index}><span><strong>Matching information blocked</strong><small>{entry.category ? entry.category[0].toUpperCase() + entry.category.slice(1) : "General"} · {entry.sourceType}</small></span><time>{new Date(entry.createdAt * 1000).toLocaleString()}</time></div>)}
                </div>
                <div className="awareness-history">
                  <div className="memory-list-heading"><strong>Learning activity ({awarenessActivity.length})</strong><button className="danger-action" type="button" onClick={() => void clearAwarenessActivity()} disabled={awarenessBusy || awarenessActivity.length === 0}>Clear activity</button></div>
                  <p className="settings-footnote">Shows when an approved in-app source produced a review suggestion, when you approved it, or when you rejected it. Only source type, source record ID, item ID, and time are stored here—never the conversation or search text. Up to the latest 500 events are displayed.</p>
                  {awarenessActivity.length === 0 ? <p className="settings-footnote">No learning activity recorded yet.</p> : awarenessActivity.map((entry) => <div className="awareness-history-entry" key={entry.id}><span><strong>{({ observed: "Suggestion created", learned: "Suggestion approved", excluded: "Suggestion rejected", blocked: "Learning blocked" } as Record<string, string>)[entry.activityType] ?? "Learning activity"}</strong><small>{entry.sourceType === "conversation" ? "Conversation" : "In-app search"}{entry.sourceRecordId !== null ? ` #${entry.sourceRecordId}` : ""}{entry.awarenessItemId !== null ? ` · Awareness item #${entry.awarenessItemId}` : ""}</small>{entry.sourceType === "conversation" && entry.sourceRecordId !== null && <button className="secondary-action" type="button" onClick={() => void viewAwarenessActivitySource(entry)} disabled={awarenessBusy}>View source</button>}</span><time>{new Date(entry.occurredAt * 1000).toLocaleString()}</time></div>)}
                </div>
                <div className="awareness-history">
                  <div className="memory-list-heading"><strong>Management history ({awarenessHistory.length})</strong><button className="danger-action" type="button" onClick={() => void clearAwarenessHistory()} disabled={awarenessBusy || awarenessHistory.length === 0}>Clear history</button></div>
                  <p className="settings-footnote">This history records actions and metadata only. It never stores the text of your Awareness items or raw conversations/searches. Deleted or replaced item fingerprints are managed separately above.</p>
                  {awarenessHistory.length === 0 ? <p className="settings-footnote">No Awareness activity recorded yet.</p> : awarenessHistory.map((entry) => <div className="awareness-history-entry" key={entry.id}><span><strong>{({ added: "Added item", updated: "Edited item", deleted: "Deleted item", cleared: "Cleared all items", exported: "Exported backup" } as Record<string, string>)[entry.eventType] ?? "Awareness activity"}</strong><small>{entry.category ? entry.category[0].toUpperCase() + entry.category.slice(1) : "General"}{entry.awarenessItemId ? ` · Item #${entry.awarenessItemId}` : ""}</small></span><time>{new Date(entry.occurredAt * 1000).toLocaleString()}</time></div>)}
                </div>
              </div>
              {awarenessNotice && <p className="memory-notice" role="status">{awarenessNotice}</p>}
            </section>
            <section className="settings-section"><div className="settings-section-title"><div><h2>Memory & privacy</h2><p>Manage saved facts and decide whether they may be used in local conversations.</p></div><span className="settings-symbol">⌑</span></div>
              <div className="setting-row"><div><strong>Use saved memories</strong><p>When enabled, up to 20 of your most recently updated entries (up to 4 KiB total) may be included in the local model prompt. Disabled by default; stored memories are never sent while this is off.</p></div><button className={memoryEnabled ? "toggle on" : "toggle"} role="switch" aria-checked={memoryEnabled} onClick={() => void toggleMemoryEnabled()}><i /></button></div>
              <div className="memory-manager">
                <div className="path-field"><label htmlFor="new-memory">Add a memory you explicitly want to save</label><textarea id="new-memory" value={memoryDraft} onChange={(event) => setMemoryDraft(event.target.value)} maxLength={2000} rows={3} placeholder="Example: I prefer explanations in simple English and Urdu when useful." /><small>{memoryDraft.length.toLocaleString()} / 2,000 characters · Nothing is extracted automatically from chats.</small></div>
                <button className="primary-action" type="button" onClick={() => void addMemory()} disabled={memoryBusy || !memoryDraft.trim()}>{memoryBusy ? "Saving…" : "Save memory"}</button>
                <p className="settings-footnote">There is no arbitrary 100-entry cap. Saved memories remain on this device until you edit or delete them. Available disk space still limits how much can be stored; midSunday will not silently discard older entries.</p>
                <p className="settings-footnote">The separate 20-entry / 4 KiB limit controls how much saved memory can be included in one local model prompt when memory is enabled. Other entries remain saved locally and are not automatically erased.</p>
                <div className="path-field"><label htmlFor="memory-search">Search saved memories</label><div className="memory-search-row"><input id="memory-search" type="search" value={memorySearchQuery} onChange={(event) => setMemorySearchQuery(event.target.value)} maxLength={256} placeholder="Search words or phrases" /><button className="secondary-action" type="button" onClick={() => void searchSavedMemories(0)} disabled={memorySearchBusy || !memorySearchQuery.trim()}>{memorySearchBusy ? "Searching…" : "Search"}</button>{memorySearchResults !== null && <button className="secondary-action" type="button" onClick={clearMemorySearch}>Clear search</button>}</div><small>Search runs locally. All entered terms must match.</small></div>
                <div className="memory-list-heading"><strong>{memorySearchResults === null ? `Saved memory entries (${memories.length})` : `Search results (${memorySearchTotal})`}</strong><div><input ref={memoryImportFileRef} className="visually-hidden-file" type="file" accept=".json,application/json" onChange={(event) => void importSavedMemories(event)} /><button className="secondary-action" type="button" onClick={() => memoryImportFileRef.current?.click()} disabled={memoryImportBusy}>{memoryImportBusy ? "Importing…" : "Import JSON"}</button><button className="secondary-action" type="button" onClick={() => void exportSavedMemories()} disabled={memories.length === 0}>Export JSON</button><button className="danger-action" type="button" onClick={() => void clearSavedMemories()} disabled={memoryBusy || memories.length === 0}>Clear all</button></div></div>
                <p className="settings-footnote">Memory JSON import/export is a portable convenience format, not the planned password-protected encrypted Backup & Restore system. Keep exported files somewhere secure.</p>
                {(memorySearchResults ?? memories).length === 0 ? <p className="settings-footnote">{memorySearchResults === null ? "No saved memories yet. Add only details you want midSunday to remember. You can edit or delete each entry later." : "No saved memories matched all of those terms."}</p> : (memorySearchResults ?? memories).map((memory) => <div className="memory-item" key={memory.id}>{editingMemoryId === memory.id ? <div className="memory-edit"><textarea value={editingMemoryDraft} onChange={(event) => setEditingMemoryDraft(event.target.value)} maxLength={2000} rows={3} /><div><button className="primary-action" type="button" onClick={() => void saveMemoryEdit()} disabled={memoryBusy || !editingMemoryDraft.trim()}>Save changes</button><button className="secondary-action" type="button" onClick={() => setEditingMemoryId(null)}>Cancel</button></div></div> : <><p>{memory.content}</p><div><button className="secondary-action" type="button" onClick={() => { setEditingMemoryId(memory.id); setEditingMemoryDraft(memory.content); }}>Edit</button><button className="danger-action" type="button" onClick={() => void deleteMemory(memory)} disabled={memoryBusy}>Delete</button></div></>}</div>)}
                {memorySearchResults !== null && <div className="memory-list-heading"><span className="settings-footnote">Showing {memorySearchOffset + 1}–{Math.min(memorySearchOffset + memorySearchResults.length, memorySearchTotal)} of {memorySearchTotal}</span><div><button className="secondary-action" type="button" onClick={() => void searchSavedMemories(Math.max(0, memorySearchOffset - 25))} disabled={memorySearchBusy || memorySearchOffset === 0}>Previous</button><button className="secondary-action" type="button" onClick={() => void searchSavedMemories(memorySearchOffset + 25)} disabled={memorySearchBusy || memorySearchOffset + memorySearchResults.length >= memorySearchTotal}>Next</button></div></div>}
                {memoryNotice && <p className="memory-notice" role="status">{memoryNotice}</p>}
              </div>
              <div className="setting-row"><div><strong>Cloud connection</strong><p>Cloud features are not connected or enabled. Memories stay on this device and are sent only to the configured local model when enabled.</p></div><span className="locked-label">OFF</span></div>
            </section>
            <section className="settings-section">
              <div className="settings-section-title"><div><h2>System & hardware</h2><p>A local snapshot helps midSunday understand this computer. It is collected only on this device.</p></div><span className="settings-symbol">⌘</span></div>
              <div className="system-monitor-panel">
                <div className="system-monitor-heading"><div><strong>Live System Monitor</strong><p>Local, read-only CPU, memory, GPU, network, system-wide and process disk I/O, and battery measurements. Sampling pauses when this settings view is left.</p><span className="system-monitor-live-state" role="status">{!monitorRunning ? "Monitoring stopped" : monitorPaused ? "Paused · history retained" : section !== "settings" ? "Paused while settings are closed" : "Sampling live"}</span></div><div className="system-monitor-controls">{monitorRunning && <button className="secondary-action" type="button" onClick={() => setMonitorPaused((paused) => !paused)}>{monitorPaused ? "Resume sampling" : "Pause sampling"}</button>}<button className="secondary-action" type="button" onClick={() => { if (monitorRunning) { setMonitorRunning(false); setMonitorPaused(false); setLiveMetrics(null); setMonitorHistory([]); setMonitorError(""); setMonitorExportNotice(""); } else { setMonitorPaused(false); setMonitorRunning(true); } }}>{monitorRunning ? "Stop & clear" : "Start live monitoring"}</button></div></div>
                {monitorRunning && <>
                  {monitorError && <p className="hardware-error" role="status">{monitorError}</p>}
                  <div className="system-monitor-grid">
                    <div className="system-monitor-card"><small>CPU · total usage</small><strong>{liveMetrics?.cpuUsagePercent === null || !liveMetrics ? (liveMetrics?.cpuStatus === "unavailable" ? "Unavailable" : "Warming up…") : liveMetrics.cpuUsagePercent.toFixed(1) + "%"}</strong>{liveMetrics?.cpuUsagePercent !== null && liveMetrics && <div className="system-monitor-track" role="meter" aria-label="Total CPU utilisation" aria-valuemin={0} aria-valuemax={100} aria-valuenow={liveMetrics.cpuUsagePercent}><i style={{ width: liveMetrics.cpuUsagePercent + "%" }} /></div>}<span>{liveMetrics?.cpuCoreUsagePercent.length ? liveMetrics.cpuCoreUsagePercent.length + " logical processors" : "Waiting for CPU samples"}</span></div>
                    <div className="system-monitor-card"><small>RAM · system-wide</small><strong>{liveMetrics ? formatModelSize(liveMetrics.usedMemoryBytes) + " / " + formatModelSize(liveMetrics.totalMemoryBytes) : "Collecting…"}</strong>{liveMetrics && liveMetrics.totalMemoryBytes > 0 && <div className="system-monitor-track" role="meter" aria-label="System RAM used" aria-valuemin={0} aria-valuemax={100} aria-valuenow={(liveMetrics.usedMemoryBytes / liveMetrics.totalMemoryBytes) * 100}><i style={{ width: (liveMetrics.usedMemoryBytes / liveMetrics.totalMemoryBytes) * 100 + "%" }} /></div>}<span>{liveMetrics ? formatModelSize(liveMetrics.availableMemoryBytes) + " available" : "Waiting for memory sample"}</span></div>
                    <div className="system-monitor-card system-monitor-cores-card"><div className="system-monitor-cores-heading"><small>CPU · per logical processor</small><span>{liveMetrics?.cpuCoreUsagePercent.length ? liveMetrics.cpuCoreUsagePercent.length + " processors" : "Per-core readings unavailable"}</span></div>{liveMetrics?.cpuCoreUsagePercent.length ? <div className="system-monitor-cores-grid">{liveMetrics.cpuCoreUsagePercent.map((usage, index) => { const value = Number.isFinite(usage) ? Math.max(0, Math.min(100, usage)) : null; return <div className="system-monitor-core" key={"cpu-core-" + index}><div><small>Core {index + 1}</small><strong>{value === null ? "—" : value.toFixed(0) + "%"}</strong></div>{value === null ? <span className="system-monitor-core-unavailable">No reading</span> : <div className="system-monitor-track" role="meter" aria-label={"Logical processor " + (index + 1) + " utilisation"} aria-valuemin={0} aria-valuemax={100} aria-valuenow={value}><i style={{ width: value + "%" }} /></div>}</div>; })}</div> : <span>Waiting for the operating system to provide per-processor samples.</span>}</div>
                    <div className="system-monitor-card"><small>midSunday · resident RAM</small><strong>{liveMetrics?.processMemory.residentBytes === null || !liveMetrics ? "Unavailable" : formatModelSize(liveMetrics.processMemory.residentBytes)}</strong><span>{liveMetrics?.processMemory.status === "detected" && liveMetrics.processMemory.virtualBytes !== null ? formatModelSize(liveMetrics.processMemory.virtualBytes) + " virtual address space" : "Own-process reading unavailable"}</span></div>
                    <div className="system-monitor-card"><small>Network · all interfaces</small><strong>↓ {formatTransferRate(liveMetrics?.downloadBytesPerSecond ?? null)}</strong><span>↑ {formatTransferRate(liveMetrics?.uploadBytesPerSecond ?? null)} · {liveMetrics?.networkStatus === "unavailable" ? "No interface counters available" : liveMetrics?.networkInterfaceCount + " interfaces · system-wide totals"}</span></div>
                    <div className="system-monitor-card"><small>Disk · system-wide</small><strong>Read {formatTransferRate(liveMetrics?.systemDiskReadBytesPerSecond ?? null)}</strong><span>Write {formatTransferRate(liveMetrics?.systemDiskWriteBytesPerSecond ?? null)} · {liveMetrics?.systemDiskStatus === "no_disks" ? "No disks reported" : liveMetrics?.systemDiskCount + " storage devices · system-wide"}</span></div>
                    <div className="system-monitor-card"><small>midSunday · disk I/O</small><strong>Read {formatTransferRate(liveMetrics?.processReadBytesPerSecond ?? null)}</strong><span>Write {formatTransferRate(liveMetrics?.processWriteBytesPerSecond ?? null)} · own process only</span></div>
                    <div className="system-monitor-card system-monitor-storage-card"><small>Storage · volume capacity</small>
                      {liveMetrics?.storageVolumes.length ? liveMetrics.storageVolumes.map((volume) => <div className="system-monitor-volume" key={volume.label}>
                        <div><strong>{volume.label}</strong><span>{volume.usedPercent === null ? "Capacity unavailable" : formatModelSize(volume.totalBytes - volume.availableBytes) + " used · " + formatModelSize(volume.availableBytes) + " free of " + formatModelSize(volume.totalBytes)}</span></div>
                        <div className="system-monitor-track" role="meter" aria-label={volume.label + " used storage"} aria-valuemin={0} aria-valuemax={100} aria-valuenow={volume.usedPercent ?? 0}><i style={{ width: (volume.usedPercent ?? 0) + "%" }} /></div>
                        <small>{volume.status === "critical" ? "Very low free space" : volume.status === "low" ? "Low free space" : volume.status === "healthy" ? "Free-space headroom looks adequate" : "Capacity information unavailable"}</small>
                      </div>) : <strong>{liveMetrics?.storageStatus === "no_volumes" ? "No volumes reported" : "Collecting…"}</strong>}
                    </div>
                    {liveMetrics?.gpu.adapters.length ? liveMetrics.gpu.adapters.map((gpu) => <div className="system-monitor-card" key={gpu.label}>
                      <small>{gpu.label} · {gpu.source.includes("NVIDIA NVML") ? "device-wide GPU" : gpu.source.startsWith("Windows PDH") ? "peak engine" : gpu.source.includes("Intel DRM GT") ? "busiest engine" : gpu.memoryKind === "metal_working_set" ? "Metal allocation only" : gpu.source.includes("AMDGPU") ? "driver GPU busy" : "GPU metric"}</small>
                      <strong>{gpu.utilizationPercent === null ? "Utilisation unavailable" : gpu.utilizationPercent.toFixed(1) + "% usage"}</strong>
                      {gpu.utilizationPercent !== null && <div className="system-monitor-track" role="meter" aria-label={gpu.label + " GPU utilisation"} aria-valuemin={0} aria-valuemax={100} aria-valuenow={gpu.utilizationPercent}><i style={{ width: gpu.utilizationPercent + "%" }} /></div>}
                      {gpu.memoryUsedBytes !== null && <><span>{gpu.memoryKind === "metal_working_set" ? (gpu.memoryTotalBytes !== null ? formatModelSize(gpu.memoryUsedBytes) + " / " + formatModelSize(gpu.memoryTotalBytes) + " recommended Metal working set" : formatModelSize(gpu.memoryUsedBytes) + " Metal resources allocated · recommended working set unavailable") : (gpu.source.includes("NVIDIA NVML") ? (gpu.memoryTotalBytes !== null ? formatModelSize(gpu.memoryUsedBytes) + " / " + formatModelSize(gpu.memoryTotalBytes) + " framebuffer memory allocated" : formatModelSize(gpu.memoryUsedBytes) + " framebuffer memory allocated · total unavailable") : (gpu.memoryTotalBytes !== null ? formatModelSize(gpu.memoryUsedBytes) + " / " + formatModelSize(gpu.memoryTotalBytes) + " dedicated memory allocated" : formatModelSize(gpu.memoryUsedBytes) + " dedicated memory in use · total unavailable"))}</span>{gpu.memoryUtilizationPercent !== null && <div className="system-monitor-track" role="meter" aria-label={gpu.label + (gpu.memoryKind === "metal_working_set" ? " recommended Metal working-set allocation" : " dedicated memory allocation")} aria-valuemin={0} aria-valuemax={100} aria-valuenow={gpu.memoryUtilizationPercent}><i style={{ width: gpu.memoryUtilizationPercent + "%" }} /></div>}</>}
                      {gpu.memoryUsedBytes === null && <span>{gpu.memoryKind === "metal_working_set" ? "Metal resource allocation unavailable" : "Dedicated-memory allocation unavailable"}</span>}
                      <span className="gpu-source">{gpu.status} · {gpu.source}</span>
                    </div>) : <div className="system-monitor-card"><small>GPU · live monitoring</small><strong>{!liveMetrics ? "Collecting…" : liveMetrics.gpu.status === "unsupported_platform" ? "Not supported on this OS yet" : liveMetrics.gpu.status === "unsupported_driver" ? "Driver telemetry unsupported" : liveMetrics.gpu.status === "no_adapters" ? "No GPU adapter detected" : "GPU telemetry unavailable"}</strong><span>{liveMetrics?.gpu.limitations ?? "Waiting for the first GPU sample."}</span></div>}
                    <div className="system-monitor-card"><small>Battery · system-wide</small><strong>{liveMetrics?.battery.chargePercent === null || !liveMetrics ? (liveMetrics?.battery.status === "no_battery" ? "No battery detected" : liveMetrics?.battery.status === "unavailable" ? "Unavailable" : "Collecting…") : liveMetrics.battery.chargePercent.toFixed(1) + "%"}</strong>{liveMetrics?.battery.chargePercent !== null && liveMetrics && <div className="system-monitor-track" role="meter" aria-label="Aggregate battery charge" aria-valuemin={0} aria-valuemax={100} aria-valuenow={liveMetrics.battery.chargePercent}><i style={{ width: liveMetrics.battery.chargePercent + "%" }} /></div>}<span>{liveMetrics?.battery.state === "not_present" ? "This device does not report a battery" : liveMetrics?.battery.state === "unavailable" ? "Battery state unavailable" : (liveMetrics?.battery.state ?? "Waiting for battery data") + (liveMetrics?.battery.batteryCount ? " · " + liveMetrics.battery.batteryCount + " battery" + (liveMetrics.battery.batteryCount === 1 ? "" : "ies") : "")}</span></div>
                  </div>
                  {liveMetrics && <section className="system-monitor-capabilities" aria-label="Measurement availability">
                    <div className="system-monitor-capabilities-heading"><strong>Measurement availability</strong><span>What this computer and its current drivers report to midSunday</span></div>
                    <div className="system-monitor-capabilities-grid">
                      {[
                        { label: "CPU", status: liveMetrics.cpuStatus, detail: liveMetrics.cpuCoreUsagePercent.length + " logical processors" },
                        { label: "System memory", status: liveMetrics.totalMemoryBytes > 0 ? "detected" : "unavailable", detail: liveMetrics.totalMemoryBytes > 0 ? formatModelSize(liveMetrics.totalMemoryBytes) + " installed" : "Capacity not reported" },
                        { label: "Network", status: liveMetrics.networkStatus, detail: liveMetrics.networkInterfaceCount + " interfaces · names are not collected" },
                        { label: "midSunday memory", status: liveMetrics.processMemory.status, detail: "This app's process only" },
                        { label: "midSunday disk I/O", status: liveMetrics.processDiskIoStatus, detail: "This app's own read/write activity" },
                        { label: "System disk I/O", status: liveMetrics.systemDiskStatus, detail: liveMetrics.systemDiskCount + " disks · operating-system counters" },
                        { label: "Storage capacity", status: liveMetrics.storageStatus, detail: liveMetrics.storageVolumes.length + " volumes · generic labels" },
                        { label: "GPU telemetry", status: liveMetrics.gpu.status, detail: liveMetrics.gpu.adapterCount + " reported adapters" },
                        { label: "Battery", status: liveMetrics.battery.status, detail: liveMetrics.battery.batteryCount + " reported batteries" },
                      ].map((source) => <div className="system-monitor-capability" key={source.label}>
                        <div><strong>{source.label}</strong><span className={"system-monitor-status system-monitor-status-" + monitorStatusTone(source.status)}>{monitorStatusLabel(source.status)}</span></div>
                        <small>{source.detail}</small>
                      </div>)}
                    </div>
                    <p>“Warming up” means a second sample is needed. “Unavailable” or “not supported” does not mean zero activity; it means the operating system or current driver did not provide a reliable reading.</p>
                  </section>}
                  <div className="system-monitor-history"><div className="system-monitor-history-heading"><div><strong>Recent activity</strong><span>{monitorHistory.length === 0 ? "Waiting for samples" : monitorHistory.length + " samples · " + (monitorHistory.length > 1 ? Math.max(0, (monitorHistory[monitorHistory.length - 1].capturedAtUnixMillis - monitorHistory[0].capturedAtUnixMillis) / 1000).toFixed(1) + " seconds" : "just started")}</span></div><div className="system-monitor-history-actions"><button className="secondary-action" type="button" onClick={exportMonitorHistoryCsv} disabled={monitorHistory.length === 0}>Export CSV</button><button className="secondary-action" type="button" onClick={() => { setMonitorHistory([]); setMonitorExportNotice(""); }} disabled={monitorHistory.length === 0}>Clear history</button></div></div>{monitorExportNotice && <p className="system-monitor-export-notice" role="status">{monitorExportNotice}</p>}{monitorHistory.some((point, index) => index > 0 && point.capturedAtUnixMillis - monitorHistory[index - 1].capturedAtUnixMillis > 2250) && <p className="system-monitor-timeline-note">Wider spaces and tooltips show longer gaps between samples; missing time is not filled with invented readings.</p>}
                    <div className="system-monitor-history-row"><small>CPU</small><div role="img" aria-label="Total CPU utilisation history, oldest to newest; missing samples are gaps">{monitorHistory.map((point, index) => point.cpu === null ? <i key={"cpu-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No CPU reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"cpu-" + index} title={monitorHistorySampleTitle(index, point.cpu.toFixed(1) + "%")} style={{ height: Math.max(2, point.cpu) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    {Array.from({ length: liveMetrics?.cpuCoreUsagePercent.length ?? 0 }, (_, coreIndex) => {
                      const currentCoreCount = liveMetrics?.cpuCoreUsagePercent.length ?? 0;
                      const samples = monitorHistory.map((point) => point.coreCount === currentCoreCount ? (point.cores[coreIndex] ?? null) : null);
                      return <div className="system-monitor-history-row system-monitor-core-history" key={"cpu-core-history-" + coreIndex}>
                        <small>{"C" + (coreIndex + 1)}</small>
                        <div role="img" aria-label={"Logical processor " + (coreIndex + 1) + " recent CPU activity; missing readings are shown as gaps"}>{samples.map((value, index) => <i key={"cpu-core-" + coreIndex + "-" + index} className={value === null ? "system-monitor-history-gap" : undefined} title={monitorHistorySampleTitle(index, value === null ? "No reading" : value.toFixed(1) + "%")} style={{ height: value === null ? "0%" : Math.max(2, value) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div>
                      </div>;
                    })}
                    <div className="system-monitor-history-row"><small>RAM</small><div role="img" aria-label="System RAM utilisation history, oldest to newest; missing samples are gaps">{monitorHistory.map((point, index) => point.ram === null ? <i key={"ram-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No RAM reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"ram-" + index} title={monitorHistorySampleTitle(index, point.ram.toFixed(1) + "%")} style={{ height: Math.max(2, point.ram) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row"><small>BAT</small><div role="img" aria-label="Battery charge percentage history, oldest to newest; missing readings are gaps">{monitorHistory.map((point, index) => point.battery === null ? <i key={"battery-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No battery charge reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"battery-" + index} title={monitorHistorySampleTitle(index, point.battery.toFixed(1) + "% charge")} style={{ height: Math.max(2, point.battery) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row"><small>RAM CAP</small><div role="img" aria-label="Operating-system-reported total system RAM capacity history, oldest to newest; missing readings are gaps">{monitorHistory.map((point, index) => point.systemTotalMemoryBytes === null ? <i key={"ram-cap-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No total system RAM reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"ram-cap-" + index} title={monitorHistorySampleTitle(index, formatModelSize(point.systemTotalMemoryBytes))} style={{ height: Math.max(2, point.systemTotalMemoryBytes / Math.max(1, ...monitorHistory.map((sample) => sample.systemTotalMemoryBytes ?? 0)) * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row system-monitor-battery-state-row"><small>BAT ST</small><div role="img" aria-label="Battery operating state history, oldest to newest; each segment represents one sampled OS-reported state">{monitorHistory.map((point, index) => <i key={"battery-state-" + index} className={"system-monitor-battery-state system-monitor-battery-state-" + point.batteryState} title={monitorHistorySampleTitle(index, point.batteryState.replace("_", " "))} />)}</div></div>
                    <div className="system-monitor-history-row system-monitor-battery-state-row"><small>CPU ST</small><div role="img" aria-label="CPU telemetry collector state history, oldest to newest">{monitorHistory.map((point, index) => <i key={"cpu-state-" + index} className={"system-monitor-battery-state system-monitor-cpu-state-" + point.cpuState} title={monitorHistorySampleTitle(index, point.cpuState.replace("_", " "))} />)}</div></div>
                    <div className="system-monitor-history-row system-monitor-battery-state-row"><small>MEM ST</small><div role="img" aria-label="midSunday process memory collector state history, oldest to newest">{monitorHistory.map((point, index) => <i key={"process-memory-state-" + index} className={"system-monitor-battery-state system-monitor-process-memory-state-" + point.processMemoryState} title={monitorHistorySampleTitle(index, point.processMemoryState.replace("_", " "))} />)}</div></div>
                    <div className="system-monitor-history-row"><small>GPU #</small><div role="img" aria-label="Operating-system-reported GPU adapter count history, oldest to newest; adapter identifiers are not retained">{monitorHistory.map((point, index) => point.gpuAdapterCount === null ? <i key={"gpu-count-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No GPU adapter count")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"gpu-count-" + index} title={monitorHistorySampleTitle(index, point.gpuAdapterCount + " reported adapters")} style={{ height: point.gpuAdapterCount === 0 ? "0%" : Math.max(2, point.gpuAdapterCount / Math.max(1, ...monitorHistory.map((sample) => sample.gpuAdapterCount ?? 0)) * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row system-monitor-battery-state-row"><small>GPU ST</small><div role="img" aria-label="GPU telemetry collector state history, oldest to newest">{monitorHistory.map((point, index) => <i key={"gpu-state-" + index} className={"system-monitor-battery-state system-monitor-gpu-state-" + point.gpuState} title={monitorHistorySampleTitle(index, point.gpuState.replace("_", " "))} />)}</div></div>
                    {Array.from({ length: Math.min(16, monitorHistory[monitorHistory.length - 1]?.storageVolumeCount ?? 0) }, (_, rank) => {
                      const currentCount = monitorHistory[monitorHistory.length - 1]?.storageVolumeCount ?? 0;
                      const values = monitorHistory.map((point) => point.storageVolumeCount === currentCount ? point.storageVolumes[rank]?.usedPercent ?? null : null);
                      const peak = Math.max(1, ...values.filter((value): value is number => value !== null));
                      const label = rank === 0 ? "VOL 1" : rank === 1 ? "VOL 2" : "VOL " + (rank + 1);
                      const description = rank === 0 ? "largest-capacity volume" : "capacity rank " + (rank + 1) + " volume";
                      return <><div className="system-monitor-history-row system-monitor-storage-history" key={"storage-rank-" + rank}>
                        <small>{label}</small>
                        <div role="img" aria-label={description + " used-capacity history, ranked by total capacity at each sample; gaps indicate a changed reported volume count or unavailable reading"}>{values.map((value, index) => value === null ? <i key={"storage-" + rank + "-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No matching storage-capacity reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"storage-" + rank + "-" + index} title={monitorHistorySampleTitle(index, value.toFixed(1) + "% used")} style={{ height: Math.max(2, value / peak * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div>
                      </div>
                      <div className="system-monitor-history-row system-monitor-battery-state-row system-monitor-storage-state-row" key={"storage-state-" + rank}><small>{label} ST</small><div role="img" aria-label={description + " storage headroom state history, oldest to newest"}>{monitorHistory.map((point, index) => {
                        const state = point.storageVolumeCount === currentCount ? point.storageVolumes[rank]?.status ?? null : null;
                        return state === null ? <i key={"storage-state-" + rank + "-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No matching storage state")} /> : <i key={"storage-state-" + rank + "-" + index} className={"system-monitor-battery-state system-monitor-storage-state-" + state} title={monitorHistorySampleTitle(index, state + " storage headroom")} />;
                      })}</div></div></>;
                    })}
                    {monitorHistory.some((point) => point.storageVolumeCount !== (monitorHistory[monitorHistory.length - 1]?.storageVolumeCount ?? 0)) && <p className="system-monitor-timeline-note">Storage volume count changed during this history. Capacity-rank comparisons and summary statistics use only samples with the current volume count.</p>}
                    {([
                      { key: "system-ram-used", label: "RAM USED", field: "systemUsedMemoryBytes" as const, format: (value: number) => formatModelSize(value), unit: "system RAM used" },
                      { key: "system-ram-available", label: "RAM FREE", field: "systemAvailableMemoryBytes" as const, format: (value: number) => formatModelSize(value), unit: "system RAM available" },
                      { key: "process-memory", label: "APP MEM", field: "processResidentBytes" as const, format: (value: number) => formatModelSize(value), unit: "resident memory" },
                      { key: "process-virtual", label: "APP VIRT", field: "processVirtualBytes" as const, format: (value: number) => formatModelSize(value), unit: "virtual address space" },
                      { key: "process-read", label: "APP READ", field: "processRead" as const, format: (value: number) => formatTransferRate(value), unit: "process disk read" },
                      { key: "process-write", label: "APP WRITE", field: "processWrite" as const, format: (value: number) => formatTransferRate(value), unit: "process disk write" },
                    ]).map((metric) => {
                      const values = monitorHistory.map((point) => point[metric.field]);
                      const peak = Math.max(1, ...values.filter((value): value is number => value !== null));
                      return <div className="system-monitor-history-row" key={metric.key}>
                        <small>{metric.label}</small>
                        <div role="img" aria-label={"midSunday " + metric.unit + " history, oldest to newest; missing readings are gaps"}>{values.map((value, index) => value === null ? <i key={metric.key + "-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No " + metric.unit + " reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={metric.key + "-" + index} title={monitorHistorySampleTitle(index, metric.format(value))} style={{ height: Math.max(2, value / peak * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div>
                      </div>;
                    })}
                    <div className="system-monitor-history-row"><small>NET IF</small><div role="img" aria-label="Operating-system-reported network interface count history, oldest to newest; count is aggregate and interface names are not collected">{monitorHistory.map((point, index) => point.networkInterfaceCount === null ? <i key={"network-count-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No network interface count")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"network-count-" + index} title={monitorHistorySampleTitle(index, point.networkInterfaceCount + " interfaces")} style={{ height: point.networkInterfaceCount === 0 ? "0%" : Math.max(2, point.networkInterfaceCount / Math.max(1, ...monitorHistory.map((sample) => sample.networkInterfaceCount ?? 0)) * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row system-monitor-battery-state-row"><small>NET ST</small><div role="img" aria-label="Aggregate network telemetry status history, oldest to newest">{monitorHistory.map((point, index) => <i key={"network-state-" + index} className={"system-monitor-battery-state system-monitor-network-state-" + point.networkState} title={monitorHistorySampleTitle(index, point.networkState.replace("_", " "))} />)}</div></div>
                    <div className="system-monitor-history-row"><small>DSK #</small><div role="img" aria-label="Operating-system-reported system disk count history, oldest to newest; count is aggregate and disk identifiers are not collected">{monitorHistory.map((point, index) => point.systemDiskCount === null ? <i key={"system-disk-count-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No system disk count")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"system-disk-count-" + index} title={monitorHistorySampleTitle(index, point.systemDiskCount + " reported disks")} style={{ height: point.systemDiskCount === 0 ? "0%" : Math.max(2, point.systemDiskCount / Math.max(1, ...monitorHistory.map((sample) => sample.systemDiskCount ?? 0)) * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row system-monitor-battery-state-row"><small>DSK ST</small><div role="img" aria-label="System-wide disk telemetry collector status history, oldest to newest">{monitorHistory.map((point, index) => <i key={"system-disk-state-" + index} className={"system-monitor-battery-state system-monitor-system-disk-state-" + point.systemDiskState} title={monitorHistorySampleTitle(index, point.systemDiskState.replace("_", " "))} />)}</div></div>
                    <div className="system-monitor-history-row system-monitor-battery-state-row"><small>APP DSK</small><div role="img" aria-label="midSunday process disk I/O telemetry collector status history, oldest to newest">{monitorHistory.map((point, index) => <i key={"process-disk-state-" + index} className={"system-monitor-battery-state system-monitor-process-disk-state-" + point.processDiskIoState} title={monitorHistorySampleTitle(index, point.processDiskIoState.replace("_", " "))} />)}</div></div>
                    <div className="system-monitor-history-row"><small>↓ NET</small><div role="img" aria-label="Aggregate network download rate history, oldest to newest; bar height is relative to this row’s recent peak and missing samples are gaps">{monitorHistory.map((point, index) => point.download === null ? <i key={"down-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No download reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"down-" + index} title={monitorHistorySampleTitle(index, formatTransferRate(point.download))} style={{ height: Math.max(2, point.download / Math.max(1, ...monitorHistory.map((sample) => sample.download ?? 0)) * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row"><small>↑ NET</small><div role="img" aria-label="Aggregate network upload rate history, oldest to newest; bar height is relative to this row’s recent peak and missing samples are gaps">{monitorHistory.map((point, index) => point.upload === null ? <i key={"up-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No upload reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"up-" + index} title={monitorHistorySampleTitle(index, formatTransferRate(point.upload))} style={{ height: Math.max(2, point.upload / Math.max(1, ...monitorHistory.map((sample) => sample.upload ?? 0)) * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row"><small>↓ DISK</small><div role="img" aria-label="System-wide disk read rate history, oldest to newest; bar height is relative to this row’s recent peak and missing samples are gaps">{monitorHistory.map((point, index) => point.diskRead === null ? <i key={"disk-read-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No disk-read reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"disk-read-" + index} title={monitorHistorySampleTitle(index, "Read " + formatTransferRate(point.diskRead))} style={{ height: Math.max(2, point.diskRead / Math.max(1, ...monitorHistory.map((sample) => sample.diskRead ?? 0)) * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    <div className="system-monitor-history-row"><small>↑ DISK</small><div role="img" aria-label="System-wide disk write rate history, oldest to newest; bar height is relative to this row’s recent peak and missing samples are gaps">{monitorHistory.map((point, index) => point.diskWrite === null ? <i key={"disk-write-" + index} className="system-monitor-history-gap" title={monitorHistorySampleTitle(index, "No disk-write reading")} style={{ marginLeft: monitorHistoryGapBefore(index) }} /> : <i key={"disk-write-" + index} title={monitorHistorySampleTitle(index, "Write " + formatTransferRate(point.diskWrite))} style={{ height: Math.max(2, point.diskWrite / Math.max(1, ...monitorHistory.map((sample) => sample.diskWrite ?? 0)) * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div></div>
                    {liveMetrics?.gpu.adapters.map((gpu) => {
                      const samples = monitorHistory.map((point) => point.gpu[gpu.label] ?? null);
                      const validSamples = samples.filter((value): value is number => value !== null);
                      if (validSamples.length === 0) return null;
                      const peak = Math.max(1, ...validSamples);
                      return <div className="system-monitor-history-row system-monitor-gpu-history" key={"gpu-history-" + gpu.label}>
                        <small>{gpu.label}</small>
                        <div role="img" aria-label={gpu.label + " recent " + (gpu.source.includes("NVIDIA NVML") ? "device-wide GPU" : gpu.source.includes("Intel DRM GT") ? "busiest engine" : gpu.source.startsWith("Windows PDH") ? "peak engine" : "GPU") + " utilisation; missing readings are shown as gaps"}>{samples.map((value, index) => <i key={gpu.label + "-" + index} className={value === null ? "system-monitor-history-gap" : undefined} title={monitorHistorySampleTitle(index, value === null ? "No reading" : value.toFixed(1) + "%")} style={{ height: value === null ? "0%" : Math.max(2, value / peak * 100) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div>
                      </div>;
                    })}
                    {liveMetrics?.gpu.adapters.map((gpu) => {
                      const samples = monitorHistory.map((point) => point.gpuMemory[gpu.label] ?? null);
                      if (!samples.some((value) => value !== null)) return null;
                      return <div className="system-monitor-history-row system-monitor-gpu-history" key={"gpu-memory-history-" + gpu.label}>
                        <small>{gpu.label} {gpu.memoryKind === "metal_working_set" ? "WS" : gpu.source.includes("NVIDIA NVML") ? "FB MEM" : "MEM"}</small>
                        <div role="img" aria-label={gpu.label + (gpu.memoryKind === "metal_working_set" ? " recent Metal allocation relative to recommended working set" : " recent dedicated-memory allocation") + "; missing readings are shown as gaps"}>{samples.map((value, index) => <i key={gpu.label + "-memory-" + index} className={value === null ? "system-monitor-history-gap" : undefined} title={monitorHistorySampleTitle(index, value === null ? "No memory reading" : value.toFixed(1) + (gpu.memoryKind === "metal_working_set" ? "% of recommended working set" : "% allocated"))} style={{ height: value === null ? "0%" : Math.max(2, Math.min(100, value)) + "%", marginLeft: monitorHistoryGapBefore(index) }} />)}</div>
                      </div>;
                    })}
                    {monitorHistory.length > 0 && <div className="system-monitor-history-axis" aria-label="History time scale"><small>{new Date(monitorHistory[0].capturedAtUnixMillis).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" })} · oldest</small><small>{new Date(monitorHistory[Math.floor((monitorHistory.length - 1) / 2)].capturedAtUnixMillis).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" })}</small><small>{new Date(monitorHistory[monitorHistory.length - 1].capturedAtUnixMillis).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" })} · newest</small></div>}
                    <section className="system-monitor-summary" aria-label="Recent activity numeric summary">
                      <div><strong>Window summary</strong><span>Latest value, average, and peak across the samples currently shown</span></div>
                      {monitorHistory.length === 0 ? <p>No samples are available yet.</p> : <>
                        <div className="system-monitor-capture-summary" aria-label="Capture timing summary">
                          <div><small>Valid intervals</small><strong>{monitorCaptureTiming.intervalCount}</strong></div>
                          <div><small>Fastest interval</small><strong>{formatMonitorDuration(monitorCaptureTiming.fastestIntervalMs)}</strong></div>
                          <div><small>Median interval</small><strong>{formatMonitorDuration(monitorCaptureTiming.medianIntervalMs)}</strong></div>
                          <div><small>Median deviation</small><strong>{formatMonitorDuration(monitorCaptureTiming.medianAbsoluteDeviationMs)}</strong></div>
                          <div><small>Average interval</small><strong>{formatMonitorDuration(monitorCaptureTiming.averageIntervalMs)}</strong></div>
                          <div><small>Longest gap</small><strong>{formatMonitorDuration(monitorCaptureTiming.longestGapMs)}</strong></div>
                          <div><small>Delayed intervals</small><strong>{monitorCaptureTiming.intervalCount === 0 ? "Unavailable" : monitorCaptureTiming.delayedIntervals}</strong></div>
                        </div>
                        <p className="system-monitor-capture-note">Timing uses positive differences between existing sample timestamps. Median is the middle interval (or midpoint of the two middle intervals). Median deviation is the median absolute distance from that median and describes typical timing variation; intervals over 2.25 seconds count as delayed. These values describe capture timing, not missing metric readings.</p>
                        {monitorHistory.some((point) => point.coreCount !== (monitorHistory[monitorHistory.length - 1]?.coreCount ?? 0)) && <p className="system-monitor-topology-note" role="status">The number of logical processors changed during this history. Per-processor statistics include only samples matching the newest processor count; older-topology samples are excluded, not treated as zero.</p>}
                        {cpuStateSummary && <p className="system-monitor-battery-state-summary">CPU telemetry samples: {cpuStateSummary}</p>}
                        {processMemoryStateSummary && <p className="system-monitor-battery-state-summary">midSunday process memory samples: {processMemoryStateSummary}</p>}
                        {gpuStateSummary && <p className="system-monitor-battery-state-summary">GPU telemetry samples: {gpuStateSummary}</p>}
                        {batteryStateSummary && <p className="system-monitor-battery-state-summary">Battery state samples: {batteryStateSummary}</p>}
                        {networkStateSummary && <p className="system-monitor-battery-state-summary">Network telemetry samples: {networkStateSummary}</p>}
                        {systemDiskStateSummary && <p className="system-monitor-battery-state-summary">System disk telemetry samples: {systemDiskStateSummary}</p>}
                        {processDiskIoStateSummary && <p className="system-monitor-battery-state-summary">midSunday process disk I/O samples: {processDiskIoStateSummary}</p>}
                        {monitorHistory.length > 0 && Array.from({ length: Math.min(16, monitorHistory[monitorHistory.length - 1]?.storageVolumeCount ?? 0) }, (_, rank) => {
                          const count = monitorHistory[monitorHistory.length - 1]?.storageVolumeCount ?? 0;
                          const counts = monitorHistory.reduce<Record<string, number>>((result, point) => {
                            if (point.storageVolumeCount === count && point.storageVolumes[rank]) {
                              const state = point.storageVolumes[rank].status;
                              result[state] = (result[state] ?? 0) + 1;
                            }
                            return result;
                          }, {});
                          const summary = ["healthy", "low", "critical", "unknown"].filter((state) => (counts[state] ?? 0) > 0).map((state) => state + ": " + counts[state]).join(" · ");
                          return summary ? <p className="system-monitor-battery-state-summary" key={"storage-state-summary-" + rank}>Volume rank {rank + 1} headroom states: {summary}</p> : null;
                        })}
                        <div className="system-monitor-summary-scroll"><table className="system-monitor-summary-table"><thead><tr><th scope="col">Metric</th><th scope="col">Latest</th><th scope="col">Average</th><th scope="col">Peak</th><th scope="col">Samples</th></tr></thead><tbody>{monitorHistorySummaryRows.map((row) => <tr key={row.label}><th scope="row">{row.label}</th><td>{row.latest}</td><td>{row.average}</td><td>{row.peak}</td><td>{row.samples}</td></tr>)}</tbody></table></div>
                      </>}
                      <p>Statistics use only available readings in the retained history window. Latest shows unavailable when the newest sample has no reading; averages and peaks never substitute missing samples with zero.</p>
                    </section>
                  </div>
                  <p className="settings-footnote">CPU usage is calculated from successive operating-system samples. Network rates aggregate byte counters across interfaces without collecting or displaying interface names. System-wide disk rates aggregate OS-reported physical/volume counters and may include activity from all applications; virtual volumes, RAID, caching, and platform-specific accounting can affect readings. Storage capacity is shown per volume with generic labels only; mount paths and device identifiers are not exposed in the live monitor. The separate midSunday process disk rates describe only this app. System RAM and midSunday's own process memory remain separate. GPU telemetry is driver-dependent: Linux NVIDIA NVML reports device-wide GPU utilisation and framebuffer allocation; Linux AMDGPU reports its driver-published busy percentage; Linux Intel DRM GT reports the busiest sampled engine; and Windows PDH reports the busiest individual engine per adapter. Intel/Windows engine readings are not universal whole-GPU percentages. GPU memory history distinguishes hardware-reported dedicated VRAM from macOS Metal resource allocation relative to Apple's recommended working set; Metal values are not dedicated VRAM, whole-system memory, free memory, or AI-available capacity. macOS GPU utilisation remains unavailable. Battery charge and state are aggregated across detected batteries where the operating system provides readings; device identifiers and serial numbers are not collected. The Recent activity history records the reported combined state separately from charge percentage. It also retains OS-reported total system RAM capacity separately from used and available bytes. Per-volume storage history records the OS-provided headroom classification (healthy, low, critical, or unknown) alongside capacity; classifications use the existing generic free-space thresholds and are not a disk-health or failure prediction.</p>
                  {liveMetrics && <p className="settings-footnote">Last sample: {new Date(liveMetrics.capturedAtUnixMillis).toLocaleTimeString()} · History is temporary and stays in memory; clearing it does not stop monitoring or change current readings.</p>}
                </>}
              </div>
              <div className="hardware-actions"><button className="secondary-action" type="button" onClick={() => void refreshHardwareSnapshot()} disabled={hardwareBusy}>{hardwareBusy ? "Checking…" : "Refresh hardware information"}</button><span>{hardwareSnapshot ? "Last checked " + new Date(hardwareSnapshot.capturedAtUnixSeconds * 1000).toLocaleString() : "Not checked yet"}</span></div>
              {hardwareError && <p className="hardware-error">{hardwareError}</p>}
              {hardwareSnapshot && <>
                <div className="hardware-grid">
                  <div className="hardware-card"><small>Operating system</small><strong>{hardwareSnapshot.osName ?? "Unknown OS"}</strong><span>{hardwareSnapshot.osVersion ?? "Version unavailable"} · {hardwareSnapshot.architecture}</span></div>
                  <div className="hardware-card"><small>Processor</small><strong>{hardwareSnapshot.cpuModel ?? "CPU model unavailable"}</strong><span>{hardwareSnapshot.physicalCoreCount === null ? "Physical cores unavailable" : hardwareSnapshot.physicalCoreCount + " physical cores"} · {hardwareSnapshot.logicalCoreCount} logical processors</span></div>
                  <div className="hardware-card"><small>Installed memory</small><strong>{formatModelSize(hardwareSnapshot.totalMemoryBytes)}</strong><span>{formatModelSize(hardwareSnapshot.availableMemoryBytes)} currently available</span></div>
                </div>
                <div className="hardware-subsection"><strong>midSunday process memory</strong>
                  {hardwareSnapshot.processMemory.status === "detected" && hardwareSnapshot.processMemory.residentBytes !== null && hardwareSnapshot.processMemory.virtualBytes !== null
                    ? <div className="hardware-process-memory"><div><small>Physical memory in use (resident)</small><strong>{formatModelSize(hardwareSnapshot.processMemory.residentBytes)}</strong></div><div><small>Virtual address space</small><strong>{formatModelSize(hardwareSnapshot.processMemory.virtualBytes)}</strong></div><span>{hardwareSnapshot.totalMemoryBytes > 0 ? ((hardwareSnapshot.processMemory.residentBytes / hardwareSnapshot.totalMemoryBytes) * 100).toFixed(1) + "% of installed RAM" : "Installed RAM percentage unavailable"}</span></div>
                    : <p className="settings-footnote">midSunday could not read its own process memory in this snapshot.</p>}
                  <p className="settings-footnote">Only the midSunday process is queried. Other running applications, process names, and command lines are not collected. Virtual address space is not the same as physical RAM use.</p>
                </div>
                <div className="hardware-subsection"><strong>CPU instruction-set capabilities</strong>
                  <p className="settings-footnote">{hardwareSnapshot.cpuInstructionSets.status === "detected" ? "Runtime-detected CPU/OS features:" : "Instruction-set detection is unavailable for this processor architecture."}</p>
                  {hardwareSnapshot.cpuInstructionSets.features.length > 0 ? <div className="cpu-feature-list">{hardwareSnapshot.cpuInstructionSets.features.map((feature) => <span className="cpu-feature" key={feature}>{feature}</span>)}</div> : <p className="settings-footnote">No optional features were reported.</p>}
                  <p className="settings-footnote">These results do not confirm that an installed AI runtime was built with matching optimizations or can use a GPU.</p>
                </div>
                <div className="hardware-assessment">
                  <div className="hardware-assessment-heading"><small>Preliminary capability assessment</small><strong>{hardwareSnapshot.assessment.suggestedMode}</strong><span>{hardwareSnapshot.assessment.memoryTier} · based on installed RAM and CPU core count</span></div>
                  <p>{hardwareSnapshot.assessment.rationale}</p>
                  {hardwareSnapshot.assessment.currentMemoryPressure && <p className="hardware-pressure" role="status">Current available memory is low compared with the installed RAM. Close unnecessary applications and refresh before attempting a demanding model workload.</p>}
                  <small className="hardware-assessment-limit">{hardwareSnapshot.assessment.limitations}</small>
                </div>
                <div className="hardware-subsection"><strong>Configured model storage</strong>
                  {hardwareSnapshot.modelStorage.status === "matched" ? <div className={"hardware-model-storage hardware-model-storage-" + (hardwareSnapshot.modelStorage.volumeStatus ?? "unknown")}>
                    <strong>{hardwareSnapshot.modelStorage.mountPoint}</strong>
                    <span>{hardwareSnapshot.modelStorage.availableBytes === null ? "Free space unavailable" : formatModelSize(hardwareSnapshot.modelStorage.availableBytes) + " free"}{hardwareSnapshot.modelStorage.freePercent === null ? "" : " · " + hardwareSnapshot.modelStorage.freePercent + "% free"}</span>
                    <span>{hardwareSnapshot.modelStorage.volumeStatus === "critical" ? "Critical free-space warning" : hardwareSnapshot.modelStorage.volumeStatus === "low" ? "Low free-space warning" : hardwareSnapshot.modelStorage.volumeStatus === "healthy" ? "General volume headroom looks adequate" : "Volume capacity status unavailable"}</span>
                  </div> : <p className="settings-footnote">{hardwareSnapshot.modelStorage.status === "not_configured" ? "Set a GGUF model path in Local AI settings to identify its storage volume." : hardwareSnapshot.modelStorage.status === "model_path_unavailable" ? "The configured model path could not be resolved. Check that the file exists and refresh." : hardwareSnapshot.modelStorage.status === "model_file_not_found" ? "The configured path is not an existing model file." : "The model storage volume could not be matched to an enumerated volume."}</p>}
                  <p className="settings-footnote">This identifies the containing volume only. It does not estimate download staging space, conversion space, context/KV cache, or runtime memory requirements.</p>
                </div>
                <div className="hardware-subsection"><strong>Storage volumes</strong>
                  {hardwareSnapshot.disks.length === 0 ? <p className="settings-footnote">No storage-volume information was available.</p> : hardwareSnapshot.disks.map((disk) => <div className={"hardware-disk hardware-disk-" + disk.status} key={disk.mountPoint}><div className="hardware-disk-heading"><strong>{disk.mountPoint}</strong><span>{formatModelSize(disk.availableBytes)} free of {formatModelSize(disk.totalBytes)} · {disk.freePercent}% free</span></div><div className="hardware-disk-track" role="meter" aria-label={"Used storage on " + disk.mountPoint} aria-valuemin={0} aria-valuemax={100} aria-valuenow={100 - disk.freePercent}><div className="hardware-disk-fill" style={{ width: (100 - disk.freePercent) + "%" }} /></div><span className="hardware-disk-status">{disk.status === "critical" ? "Very low free space" : disk.status === "low" ? "Low free space" : disk.status === "healthy" ? "Free-space headroom looks adequate" : "Capacity information unavailable"}</span></div>)}
                </div>
                <div className="hardware-subsection"><strong>Graphics adapters (DXGI on Windows)</strong>
                  <div className="hardware-assessment">
                    <div className="hardware-assessment-heading"><small>GPU memory headroom (current process)</small><strong>{hardwareSnapshot.gpuMemoryHeadroom.status === "detected" ? "Reported for all detected hardware adapters" : hardwareSnapshot.gpuMemoryHeadroom.status === "partial" ? "Partially available" : hardwareSnapshot.gpuMemoryHeadroom.status === "unsupported_platform" ? "Not supported on this platform" : hardwareSnapshot.gpuMemoryHeadroom.status === "no_adapters" ? "No adapters to assess" : "Unavailable"}</strong><span>{hardwareSnapshot.gpuMemoryHeadroom.adaptersWithLocalBudget} of {hardwareSnapshot.gpuMemoryHeadroom.assessedAdapterCount} physical adapters have a usable local budget</span></div>
                    <p>{hardwareSnapshot.gpuMemoryHeadroom.adaptersWithCriticalHeadroom} critical · {hardwareSnapshot.gpuMemoryHeadroom.adaptersWithConstrainedHeadroom} constrained · {hardwareSnapshot.gpuMemoryHeadroom.adaptersWithReportedHeadroom} with at least 1 GiB and 20% reported reservation headroom</p>
                    {hardwareSnapshot.gpuMemoryHeadroom.lowestAvailableForReservationBytes !== null && <p>Lowest reported reservation headroom: {formatModelSize(hardwareSnapshot.gpuMemoryHeadroom.lowestAvailableForReservationBytes)} ({hardwareSnapshot.gpuMemoryHeadroom.lowestHeadroomPercent}% of that adapter's OS budget)</p>}
                    <small className="hardware-assessment-limit">{hardwareSnapshot.gpuMemoryHeadroom.limitations}</small>
                  </div>
                  <p className="settings-footnote">{hardwareSnapshot.gpu.status === "detected" ? "Display adapters reported by Windows:" : hardwareSnapshot.gpu.status === "partial" ? "Windows returned a partial display-adapter inventory; some adapter details may be missing." : hardwareSnapshot.gpu.status === "unsupported_platform" ? "DXGI adapter inventory is currently implemented for Windows only." : hardwareSnapshot.gpu.status === "no_adapters" ? "Windows did not report a display adapter." : "GPU adapter information is unavailable on this system."}</p>
                  {hardwareSnapshot.gpu.adapters.map((adapter, index) => <div className="hardware-gpu" key={adapter.vendorId + "-" + adapter.deviceId + "-" + index}><strong>{adapter.name}</strong><span>Vendor 0x{adapter.vendorId.toString(16).padStart(4, "0")} · Device 0x{adapter.deviceId.toString(16).padStart(4, "0")}</span><span>Dedicated video memory: {formatModelSize(adapter.dedicatedVideoMemoryBytes)}</span><span>Dedicated system memory: {formatModelSize(adapter.dedicatedSystemMemoryBytes)} · Shared system memory: {formatModelSize(adapter.sharedSystemMemoryBytes)}</span>{adapter.isSoftware && <span>Software adapter (not a physical GPU)</span>}
                    <span>Process memory-budget query (DXGI node {adapter.memoryBudget.nodeIndex}): {adapter.memoryBudget.status === "detected" ? "Available" : adapter.memoryBudget.status === "partial" ? "Partially available" : adapter.memoryBudget.status === "unsupported_interface" ? "Not supported by this adapter" : "Unavailable"}</span>
                    {adapter.memoryBudget.local && <span>Local GPU segment: {formatModelSize(adapter.memoryBudget.local.currentUsageBytes)} used / {formatModelSize(adapter.memoryBudget.local.budgetBytes)} budget · {formatModelSize(adapter.memoryBudget.local.availableForReservationBytes)} available for reservation</span>}
                    {!adapter.memoryBudget.local && adapter.memoryBudget.localErrorCode !== null && <span>Local segment query failed (HRESULT 0x{(adapter.memoryBudget.localErrorCode >>> 0).toString(16).padStart(8, "0").toUpperCase()})</span>}
                    {adapter.memoryBudget.nonLocal && <span>Non-local segment: {formatModelSize(adapter.memoryBudget.nonLocal.currentUsageBytes)} used / {formatModelSize(adapter.memoryBudget.nonLocal.budgetBytes)} budget</span>}
                    {!adapter.memoryBudget.nonLocal && adapter.memoryBudget.nonLocalErrorCode !== null && <span>Non-local segment query failed (HRESULT 0x{(adapter.memoryBudget.nonLocalErrorCode >>> 0).toString(16).padStart(8, "0").toUpperCase()})</span>}
                  </div>)}
                  <p className="settings-footnote">Memory values are a point-in-time snapshot for midSunday's process, not total free GPU memory. The OS may change the budget. Non-local memory is system-backed; no memory is reserved or changed by this check. Runtime acceleration is still not verified.</p>
                </div>
                <div className="hardware-note">This assessment does not select a model, change performance settings, download anything, or guarantee compatibility.</div>
              </>}
              <div className="setting-row"><div><strong>Launch at sign-in</strong><p>Start midSunday automatically when you sign in to Windows, Linux, or macOS. This only registers the app with your operating system; it does not start an AI model or connect to the internet.</p></div><button className={launchAtLogin ? "toggle on" : "toggle"} type="button" role="switch" aria-label="Launch midSunday at sign-in" aria-checked={launchAtLogin} aria-busy={launchAtLoginBusy} disabled={launchAtLoginBusy} onClick={() => void toggleLaunchAtLogin()}><i /></button></div>{launchAtLoginError && <p className="hardware-error" role="status">{launchAtLoginError}</p>}
            </section>
            <section className="settings-section database-backup-section">
              <div className="settings-section-title"><div><h2>Local database backup</h2><p>Create a standalone copy of midSunday's local database, including conversations, saved memories, and Awareness data.</p></div><span className="settings-symbol">⇧</span></div>
              <div className="database-backup-card">
                <div><strong>Keep a copy of your personal data</strong><p>The backup is created on this device only and verified before the app reports success. It does not include model files or separate application settings, and restore is not available yet.</p></div>
                <button className="secondary-action" type="button" onClick={() => void createLocalDatabaseBackup()} disabled={databaseBackupBusy}>{databaseBackupBusy ? "Creating and verifying…" : "Create local database backup"}</button>
                <button className="secondary-action" type="button" onClick={() => void verifyLocalDatabaseBackup()} disabled={databaseVerifyBusy}>{databaseVerifyBusy ? "Checking backup…" : "Verify existing backup"}</button>
                <div className="database-backup-password-fields">
                  <label>Encryption password<input type="password" autoComplete="new-password" value={encryptedBackupPassword} onChange={(event) => setEncryptedBackupPassword(event.target.value)} maxLength={1024} placeholder="At least 12 characters" /></label>
                  <label>Confirm password<input type="password" autoComplete="new-password" value={encryptedBackupPasswordConfirm} onChange={(event) => setEncryptedBackupPasswordConfirm(event.target.value)} maxLength={1024} placeholder="Enter the same password again" /></label>
                  <button className="primary-action" type="button" onClick={() => void createEncryptedLocalDatabaseBackup()} disabled={encryptedBackupBusy}>{encryptedBackupBusy ? "Encrypting and verifying…" : "Create encrypted backup"}</button>
                  <label>Backup password for verification<input type="password" autoComplete="off" value={encryptedVerifyPassword} onChange={(event) => setEncryptedVerifyPassword(event.target.value)} maxLength={1024} placeholder="Enter backup password" /></label>
                  <button className="secondary-action" type="button" onClick={() => void verifyEncryptedLocalDatabaseBackup()} disabled={encryptedVerifyBusy}>{encryptedVerifyBusy ? "Decrypting and checking…" : "Verify encrypted backup"}</button>
                  <button className="secondary-action" type="button" onClick={() => void previewEncryptedDatabaseRestore()} disabled={encryptedVerifyBusy}>{encryptedVerifyBusy ? "Preparing preview…" : "Preview restore impact"}</button>
                </div>
              </div>
              <p className="settings-footnote">The standard .sqlite3 backup is unencrypted. The separate .msbackup option uses password-derived authenticated encryption and is verified before saving. Use a unique password of at least 12 characters; midSunday never stores it, and it cannot be recovered if lost. Existing files are never overwritten. Backups stay local; cloud transfer and actual restore are not implemented. The read-only restore impact preview compares aggregate record counts without changing either database.</p>
              {encryptedBackupStatus && <p className="database-backup-status" role="status" aria-live="polite">{encryptedBackupStatus}</p>}
              {encryptedBackupError && <p className="hardware-error" role="alert">{encryptedBackupError}</p>}
              {encryptedVerifyStatus && <p className="database-backup-status" role="status" aria-live="polite">{encryptedVerifyStatus}</p>}
              {encryptedVerifyError && <p className="hardware-error" role="alert">{encryptedVerifyError}</p>}
              {databaseBackupStatus && <p className="database-backup-status" role="status" aria-live="polite">{databaseBackupStatus}</p>}
              {databaseBackupError && <p className="hardware-error" role="alert">{databaseBackupError}</p>}
              {databaseVerifyStatus && <p className="database-backup-status" role="status" aria-live="polite">{databaseVerifyStatus}</p>}
              {databaseVerifyError && <p className="hardware-error" role="alert">{databaseVerifyError}</p>}
            </section>
            <section className="settings-section diagnostics-section">
              <div className="settings-section-title"><div><h2>Diagnostics</h2><p>Run a read-only local health check. No conversations, memories, file paths, or private content are collected.</p></div><span className="settings-symbol">⌁</span></div>
              <div className="diagnostics-actions"><button className="secondary-action" type="button" onClick={() => void runDiagnostics()} disabled={diagnosticsBusy}>{diagnosticsBusy ? "Checking local files…" : "Run local health check"}</button><span className="settings-footnote">Checks app build information, SQLite integrity, model catalogue, configured server/model files, local engine state, audio-device availability, storage, and available system memory.</span></div>
              {diagnosticsSnapshot && <div className="diagnostics-actions">
                <button className="secondary-action" type="button" onClick={() => { setDiagnosticsExportReviewed(true); setDiagnosticsExportStatus(""); }} disabled={diagnosticsExportBusy || diagnosticsExportReviewed}>Review report contents</button>
                <button className="secondary-action" type="button" onClick={() => void exportDiagnosticsReport()} disabled={diagnosticsExportBusy || !diagnosticsExportReviewed}>{diagnosticsExportBusy ? "Saving report…" : "Save reviewed report"}</button>
                <span className="settings-footnote">Review the included information before saving. The report is created only after you choose a destination and is never uploaded automatically.</span>
              </div>}
              {diagnosticsSnapshot && (() => {
                const findings = getDiagnosticFindings(diagnosticsSnapshot);
                const attentionCount = findings.filter((finding) => finding.level === "attention").length;
                const overall = attentionCount > 0 ? "attention" : findings.length > 0 ? "incomplete" : "healthy";
                return <div className={"diagnostics-summary diagnostics-summary-" + overall} role="status" aria-live="polite">
                  <div className="diagnostics-summary-heading">
                    <div><span className="diagnostics-summary-kicker">LOCAL HEALTH OVERVIEW</span><strong>{overall === "healthy" ? "No issues found" : overall === "attention" ? "Some checks need attention" : "Setup is not complete yet"}</strong></div>
                    <span className={"diagnostics-summary-count diagnostics-count-" + overall}>{attentionCount > 0 ? attentionCount + " to review" : findings.length > 0 ? findings.length + " note" + (findings.length === 1 ? "" : "s") : "All clear"}</span>
                  </div>
                  {findings.length === 0
                    ? <p>Database integrity, configured local files, and checked storage volumes look healthy. The AI engine may still be stopped; that is normal when you are not using it.</p>
                    : <ul>{findings.map((finding) => <DiagnosticHealthFinding key={finding.id} title={finding.title} level={finding.level} message={finding.message} code={finding.code} actionLabel={finding.actionLabel} onAction={finding.actionLabel && finding.actionTarget ? () => jumpToDiagnosticSetting(finding.actionTarget!) : undefined} />)}</ul>}
                  <small>This is guidance from a read-only snapshot, not an automatic repair. Unconfigured items are informational; a stopped engine is not treated as a fault.</small>
                </div>;
              })()}
              {diagnosticsSnapshot && diagnosticsExportReviewed && <div className="diagnostics-grid" role="region" aria-label="Diagnostic report contents preview">
                <div className="diagnostic-item"><span>Included: application</span><strong>midSunday {diagnosticsSnapshot.appVersion}</strong><small>{diagnosticsSnapshot.operatingSystem} · {diagnosticsSnapshot.architecture}</small></div>
                <div className="diagnostic-item"><span>Included: database health</span><strong>{diagnosticsSnapshot.database.status.replace(/_/g, " ")}</strong><small>Schema v{diagnosticsSnapshot.database.schemaVersion} · {diagnosticsSnapshot.database.detail}</small></div>
                <div className="diagnostic-item"><span>Included: model catalogue</span><strong>{diagnosticsSnapshot.modelCount === null ? "Unavailable" : diagnosticsSnapshot.modelCount + " registered"}</strong></div>
                <div className="diagnostic-item"><span>Included: server check</span><strong>{diagnosticsSnapshot.serverExecutable.status.replace(/_/g, " ")}</strong><small>{diagnosticsSnapshot.serverExecutable.detail}</small></div>
                <div className="diagnostic-item"><span>Included: GGUF check</span><strong>{diagnosticsSnapshot.modelFile.status.replace(/_/g, " ")}</strong><small>{diagnosticsSnapshot.modelFile.detail}</small></div>
                <div className="diagnostic-item"><span>Included: microphone availability</span><strong>{diagnosticsSnapshot.audioInput.status.replace(/_/g, " ")}</strong><small>{diagnosticsSnapshot.audioInput.detail}</small></div>
                <div className="diagnostic-item"><span>Included: speaker availability</span><strong>{diagnosticsSnapshot.audioOutput.status.replace(/_/g, " ")}</strong><small>{diagnosticsSnapshot.audioOutput.detail}</small></div>
                <div className="diagnostic-item"><span>Included: available system memory</span><strong>{diagnosticsSnapshot.memory.status.replace(/_/g, " ")}</strong><small>{formatModelSize(diagnosticsSnapshot.memory.availableBytes)} available of {formatModelSize(diagnosticsSnapshot.memory.totalBytes)} · {diagnosticsSnapshot.memory.detail}</small></div>
                <div className="diagnostic-item"><span>Included: engine state</span><strong>{diagnosticsSnapshot.runtimeStatus.replace(/([A-Z])/g, " $1").replace(/_/g, " ")}</strong></div>
                <div className="diagnostic-item"><span>Included: app data storage</span><strong>{diagnosticsSnapshot.appDataVolume.status.replace(/_/g, " ")}</strong><small>{getDiagnosticStorageSummary(diagnosticsSnapshot.appDataVolume)?.label ?? diagnosticsSnapshot.appDataVolume.detail}</small></div>
                <div className="diagnostic-item"><span>Included: model storage</span><strong>{diagnosticsSnapshot.modelVolume.status.replace(/_/g, " ")}</strong><small>{getDiagnosticStorageSummary(diagnosticsSnapshot.modelVolume)?.label ?? diagnosticsSnapshot.modelVolume.detail}</small></div>
                <div className="diagnostic-item"><span>Included: health-check time</span><strong>{new Date(diagnosticsSnapshot.checkedAtUnixSeconds * 1000).toLocaleString()}</strong><small>When this local diagnostic snapshot was collected.</small></div>
                <div className="diagnostic-item"><span>Added when saved</span><strong>Report timestamp</strong><small>Generated locally at export time.</small></div>
                <div className="diagnostic-item"><span>Not included</span><strong>Private content and identifiers</strong><small>No conversations, memories, credentials, local paths, model contents, hardware identifiers, or process IDs.</small></div>
              </div>}
              {diagnosticsExportStatus && <p className="settings-footnote" role="status" aria-live="polite">{diagnosticsExportStatus}</p>}
              {diagnosticsError && <p className="hardware-error" role="alert">{diagnosticsError}</p>}
              {diagnosticsSnapshot && <div className="diagnostics-grid" aria-live="polite">
                <div className="diagnostic-item"><span>Application</span><strong>midSunday {diagnosticsSnapshot.appVersion}</strong><small>{diagnosticsSnapshot.operatingSystem} · {diagnosticsSnapshot.architecture}</small><small>Checked {new Date(diagnosticsSnapshot.checkedAtUnixSeconds * 1000).toLocaleString()}</small></div>
                <div className="diagnostic-item"><span>Conversation database</span><strong className={"diagnostic-status diagnostic-" + diagnosticsSnapshot.database.status}>{diagnosticsSnapshot.database.status.replace(/_/g, " ")}</strong><small>Schema v{diagnosticsSnapshot.database.schemaVersion} · {diagnosticsSnapshot.database.detail}</small></div>
                <div className="diagnostic-item"><span>Local model catalogue</span><strong>{diagnosticsSnapshot.modelCount === null ? "Unavailable" : diagnosticsSnapshot.modelCount + " registered"}</strong><small>Only catalogue metadata is counted here.</small></div>
                <div className="diagnostic-item"><span>Server executable</span><strong className={"diagnostic-status diagnostic-" + diagnosticsSnapshot.serverExecutable.status}>{diagnosticsSnapshot.serverExecutable.status.replace(/_/g, " ")}</strong><small>{diagnosticsSnapshot.serverExecutable.detail}</small></div>
                <div className="diagnostic-item"><span>Configured GGUF model</span><strong className={"diagnostic-status diagnostic-" + diagnosticsSnapshot.modelFile.status}>{diagnosticsSnapshot.modelFile.status.replace(/_/g, " ")}</strong><small>{diagnosticsSnapshot.modelFile.detail}</small></div>
                <div className="diagnostic-item"><span>Microphone availability</span><strong className={"diagnostic-status diagnostic-" + diagnosticsSnapshot.audioInput.status}>{diagnosticsSnapshot.audioInput.status.replace(/_/g, " ")}</strong><small>{diagnosticsSnapshot.audioInput.detail}</small></div>
                <div className="diagnostic-item"><span>Speaker availability</span><strong className={"diagnostic-status diagnostic-" + diagnosticsSnapshot.audioOutput.status}>{diagnosticsSnapshot.audioOutput.status.replace(/_/g, " ")}</strong><small>{diagnosticsSnapshot.audioOutput.detail}</small></div>
                <div className="diagnostic-item"><span>Available system memory</span><strong className={"diagnostic-status diagnostic-" + diagnosticsSnapshot.memory.status}>{diagnosticsSnapshot.memory.status.replace(/_/g, " ")}</strong><small>{formatModelSize(diagnosticsSnapshot.memory.availableBytes)} available of {formatModelSize(diagnosticsSnapshot.memory.totalBytes)} · {diagnosticsSnapshot.memory.detail}</small></div>
                <div className="diagnostic-item"><span>Local AI engine</span><strong>{diagnosticsSnapshot.runtimeStatus.replace(/([A-Z])/g, " $1").replace(/_/g, " ")}</strong><small>Reports the current managed runtime state only.</small></div>
                <div className="diagnostic-item"><span>App data volume</span><strong className={"diagnostic-status diagnostic-" + diagnosticsSnapshot.appDataVolume.status}>{diagnosticsSnapshot.appDataVolume.status.replace(/_/g, " ")}</strong><small>{getDiagnosticStorageSummary(diagnosticsSnapshot.appDataVolume)?.label ?? diagnosticsSnapshot.appDataVolume.detail}</small><DiagnosticStorageMeter volume={diagnosticsSnapshot.appDataVolume} /></div>
                <div className="diagnostic-item"><span>Model volume</span><strong className={"diagnostic-status diagnostic-" + diagnosticsSnapshot.modelVolume.status}>{diagnosticsSnapshot.modelVolume.status.replace(/_/g, " ")}</strong><small>{getDiagnosticStorageSummary(diagnosticsSnapshot.modelVolume)?.label ?? diagnosticsSnapshot.modelVolume.detail}</small><DiagnosticStorageMeter volume={diagnosticsSnapshot.modelVolume} /></div>
              </div>}
              <DiagnosticIncidentHistory />
              <p className="settings-footnote">The server check verifies file type and platform execute permission without launching it. A configured registered model is checked against its saved size and SHA-256 fingerprint; an unregistered model receives only a GGUF header check. Large model fingerprint checks may take time. Microphone diagnostics only enumerate input devices: they do not open the microphone, test recording permissions, or capture audio. Device names and identifiers are not included. No model is launched, repaired, or changed. Reports are never uploaded automatically.</p>
            </section>
            <div className="settings-footnote">Local memory is stored separately from conversation history. Clearing chats does not delete memories; use the memory controls above to manage them.</div>
          </div>
        )}

        <footer className="statusbar">
          <div className="core-status"><span className={backendState === "connected" ? "core-dot good" : backendState === "error" ? "core-dot bad" : "core-dot"} />{statusLabel}</div>
          <div className="statusbar-right"><span>AI engine <b>{runtimeStatus.status === "ready" ? "Ready" : runtimeStatus.status}</b></span><span>Hardware <b>{hardwareSnapshot ? "Detected" : "Unavailable"}</b></span><span className="status-detail" title={backendMessage}>Rust foundation</span></div>
        </footer>
      </section>
    </main>
  );
}
