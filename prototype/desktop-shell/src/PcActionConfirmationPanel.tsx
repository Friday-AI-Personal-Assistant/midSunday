import { useEffect, useRef, useState, type FormEvent } from "react";
import { invoke } from "@tauri-apps/api/core";
import { isCurrentFolderScopeRequest } from "./fileScopeRequestGuard.ts";
import { isCurrentAsyncRequest } from "./asyncRequestGuard.ts";
import { releaseExclusiveOperation, tryAcquireExclusiveOperation } from "./exclusiveAsyncOperation.ts";
import { isValidPcFilePreviewResult, isValidPcFileSearchResult, type PcFilePreviewResult, type PcFileSearchResult } from "./fileScopeResponseValidation.ts";
import {
  isSamePcActionPreview,
  isValidPcActionApprovalAcknowledgement,
  isValidPcActionCancellationResult,
  isValidDiscoveredApplication,
  isValidDiscoveredApplications,
  isValidPcControlSettings,
  isValidPreparedPcAction,
  isValidRegisteredFolderScope,
  type DiscoveredApplication,
  type PcActionKind,
  type PcActionPreview,
  type PreparedPcAction,
  type RegisteredFolderScope,
} from "./pcControlResponseValidation.ts";
import { open } from "@tauri-apps/plugin-dialog";

type PendingApproval = PreparedPcAction & { requestJson: string };

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

export function PcActionConfirmationPanel({ onSharePreview }: { onSharePreview: (path: string, content: string) => boolean }) {
  const [websiteUrl, setWebsiteUrl] = useState("");
  const [folderScope, setFolderScope] = useState<RegisteredFolderScope | null>(null);
  const [fileSearchQuery, setFileSearchQuery] = useState("");
  const [fileSearchResult, setFileSearchResult] = useState<PcFileSearchResult | null>(null);
  const [fileSearchBusy, setFileSearchBusy] = useState(false);
  const [filePreview, setFilePreview] = useState<{ path: string; result: PcFilePreviewResult } | null>(null);
  const [filePreviewBusyPath, setFilePreviewBusyPath] = useState<string | null>(null);
  const [sharingPreview, setSharingPreview] = useState(false);
  const [filePreviewNotice, setFilePreviewNotice] = useState("File preview is off until you enable its separate permission in PC Control settings.");
  const [fileSearchNotice, setFileSearchNotice] = useState("File discovery is off until you enable its separate permission in PC Control settings.");
  const [applications, setApplications] = useState<DiscoveredApplication[]>([]);
  const [applicationSearch, setApplicationSearch] = useState("");
  const [selectedApplication, setSelectedApplication] = useState<DiscoveredApplication | null>(null);
  const [applicationsBusy, setApplicationsBusy] = useState(false);
  const [applicationsNotice, setApplicationsNotice] = useState("Application discovery has not been run yet.");
  const [pending, setPending] = useState<PendingApproval | null>(null);
  const [busy, setBusy] = useState(false);
  const [notice, setNotice] = useState("Website, application, and user-selected folder actions each require their individual PC Control permission.");
  const [completedPreview, setCompletedPreview] = useState<PcActionPreview | null>(null);
  const pendingRef = useRef<PendingApproval | null>(null);
  const panelMountedRef = useRef(true);
  const activeFolderScopeIdRef = useRef<string | null>(null);
  const folderPickerRequestIdRef = useRef(0);
  const pcActionRequestIdRef = useRef(0);
  const fileSearchRequestIdRef = useRef(0);
  const filePreviewRequestIdRef = useRef(0);
  const applicationCatalogRequestIdRef = useRef(0);
  const applicationSelectionRequestIdRef = useRef(0);
  const pcActionOperationRef = useRef(false);
  const fileSearchOperationRef = useRef(false);
  const filePreviewOperationRef = useRef(false);
  const previewShareOperationRef = useRef(false);
  const previewShareRequestIdRef = useRef(0);
  const applicationCatalogOperationRef = useRef(false);
  const applicationSelectionOperationRef = useRef(false);

  useEffect(() => { pendingRef.current = pending; }, [pending]);
  const isCurrentPanelRequest = (requestId: number, activeId: number) =>
    isCurrentAsyncRequest(requestId, activeId, panelMountedRef.current);

  useEffect(() => {
    panelMountedRef.current = true;
    return () => {
      // Invalidate outstanding UI work before best-effort native approval cleanup.
      panelMountedRef.current = false;
      folderPickerRequestIdRef.current += 1;
      pcActionRequestIdRef.current += 1;
      fileSearchRequestIdRef.current += 1;
      filePreviewRequestIdRef.current += 1;
      previewShareRequestIdRef.current += 1;
      applicationCatalogRequestIdRef.current += 1;
      applicationSelectionRequestIdRef.current += 1;
      activeFolderScopeIdRef.current = null;
      const current = pendingRef.current;
      pendingRef.current = null;
      if (current) void invoke("cancel_pc_action", { approvalId: current.approvalId }).catch(() => undefined);
    };
  }, []);

  async function prepareRequest(requestJson: string, expectedAction: PcActionKind) {
    if (!panelMountedRef.current || busy || pending || !tryAcquireExclusiveOperation(pcActionOperationRef)) return;
    const requestId = ++pcActionRequestIdRef.current;
    setBusy(true);
    setCompletedPreview(null);
    setNotice("Checking the request against your saved native permissions…");
    try {
      const prepared = await invoke<unknown>("prepare_pc_action", { requestJson });
      if (!isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) {
        if (isValidPreparedPcAction(prepared, expectedAction)) void invoke("cancel_pc_action", { approvalId: prepared.approvalId }).catch(() => undefined);
        return;
      }
      if (!isValidPreparedPcAction(prepared, expectedAction)) {
        throw new Error("The native approval service returned an invalid preview.");
      }
      const nextPending = { ...prepared, requestJson };
      pendingRef.current = nextPending;
      setPending(nextPending);
      setNotice(`Review this exact target. The preview expires in about ${prepared.expiresInSeconds} seconds.`);
    } catch (error) {
      if (isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) setNotice(`Could not prepare this request: ${errorMessage(error)}`);
    } finally {
      if (isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) setBusy(false);
      releaseExclusiveOperation(pcActionOperationRef);
    }
  }

  async function prepareWebsite(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const url = websiteUrl.trim();
    if (url) await prepareRequest(JSON.stringify({ action: "openWebsite", arguments: { url } }), "openWebsite");
  }

  async function chooseFolder() {
    if (!panelMountedRef.current || busy || pending || !tryAcquireExclusiveOperation(pcActionOperationRef)) return;
    // Native folder dialogs can overlap before React has a chance to disable the
    // button. Only the most recently opened picker may register or publish a scope.
    const requestId = ++folderPickerRequestIdRef.current;
    setNotice("Waiting for the folder selected in the operating-system picker…");
    try {
      const selected = await open({ directory: true, multiple: false, title: "Choose a folder to open" });
      if (!isCurrentPanelRequest(requestId, folderPickerRequestIdRef.current)) return;
      if (typeof selected !== "string") return;
      // Invalidate the previous capability as soon as replacement begins. In-flight
      // search, preview, and share operations must not outlive the user's new choice.
      activeFolderScopeIdRef.current = null;
      fileSearchRequestIdRef.current += 1;
      filePreviewRequestIdRef.current += 1;
      setFileSearchBusy(false);
      setFilePreviewBusyPath(null);
      setFolderScope(null);
      setFileSearchResult(null);
      setFilePreview(null);
      setFileSearchNotice("A new folder was selected; choose it again before searching.");
      setFilePreviewNotice("A new folder was selected; reopen a file preview before sharing.");
      setBusy(true);
      setNotice("Registering the exact folder selected in the native picker…");
      const registered = await invoke<unknown>("register_pc_folder_scope", { selectedPath: selected });
      if (!isCurrentPanelRequest(requestId, folderPickerRequestIdRef.current)) return;
      if (!isValidRegisteredFolderScope(registered)) {
        activeFolderScopeIdRef.current = null;
        setFolderScope(null);
        setFileSearchResult(null);
        setFilePreview(null);
        throw new Error("The native folder-scope service returned an invalid selection.");
      }
      activeFolderScopeIdRef.current = registered.scopeId;
      setFolderScope(registered);
      setFileSearchResult(null);
      setFilePreview(null);
      setFilePreviewNotice("Folder selected. File preview requires its separate permission in PC Control settings.");
      setFileSearchNotice("Folder selected. Search is available only if File discovery is enabled in PC Control permissions.");
      setNotice("Folder selected for this app session only. It will need to be selected again after restarting midSunday.");
    } catch (error) {
      if (isCurrentPanelRequest(requestId, folderPickerRequestIdRef.current)) {
        setNotice(`The folder was not selected: ${errorMessage(error)}`);
      }
    } finally {
      if (isCurrentPanelRequest(requestId, folderPickerRequestIdRef.current)) setBusy(false);
      releaseExclusiveOperation(pcActionOperationRef);
    }
  }

  async function searchSelectedFolder(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    const query = fileSearchQuery.trim();
    if (!panelMountedRef.current || !folderScope || !query || fileSearchBusy || busy || pending || !tryAcquireExclusiveOperation(fileSearchOperationRef)) return;
    const requestedScopeId = folderScope.scopeId;
    const requestId = ++fileSearchRequestIdRef.current;
    setFileSearchBusy(true);
    setFileSearchResult(null);
    setFilePreview(null);
    setFileSearchNotice("Searching names inside the selected folder…");
    try {
      const result = await invoke<unknown>("search_pc_files", { scopeId: requestedScopeId, query });
      if (!isCurrentPanelRequest(requestId, fileSearchRequestIdRef.current) ||
          !isCurrentFolderScopeRequest(requestedScopeId, activeFolderScopeIdRef.current)) return;
      if (!isValidPcFileSearchResult(result)) {
        throw new Error("The native file-discovery service returned invalid results.");
      }
      setFileSearchResult(result);
      setFileSearchNotice(result.entries.length
        ? "Found " + result.entries.length + " matching names after scanning " + result.scannedEntries + " entries." + (result.truncated ? " Results are limited; refine your search." : "")
        : "No matching file or folder names were found.");
    } catch (error) {
      if (!isCurrentPanelRequest(requestId, fileSearchRequestIdRef.current) ||
          !isCurrentFolderScopeRequest(requestedScopeId, activeFolderScopeIdRef.current)) return;
      setFileSearchNotice("File discovery did not run: " + errorMessage(error));
    } finally {
      if (isCurrentPanelRequest(requestId, fileSearchRequestIdRef.current)) setFileSearchBusy(false);
      releaseExclusiveOperation(fileSearchOperationRef);
    }
  }


  async function previewSelectedFile(relativePath: string) {
    if (!panelMountedRef.current || !folderScope || filePreviewBusyPath || busy || pending || !tryAcquireExclusiveOperation(filePreviewOperationRef)) return;
    const requestedScopeId = folderScope.scopeId;
    const requestId = ++filePreviewRequestIdRef.current;
    setFilePreviewBusyPath(relativePath);
    setFilePreview(null);
    setFilePreviewNotice("Reading a bounded text preview through the selected folder's read-only capability…");
    try {
      const result = await invoke<unknown>("preview_pc_file", {
        scopeId: requestedScopeId,
        relativePath,
      });
      if (!isCurrentPanelRequest(requestId, filePreviewRequestIdRef.current) ||
          !isCurrentFolderScopeRequest(requestedScopeId, activeFolderScopeIdRef.current)) return;
      if (!isValidPcFilePreviewResult(result, relativePath)) {
        throw new Error("The native file-preview service returned invalid or over-limit data.");
      }
      setFilePreview({ path: relativePath, result });
      setFilePreviewNotice("Preview loaded. " + result.bytesRead.toLocaleString() + " bytes displayed; " +
        result.sessionBytesUsed.toLocaleString() + " of " + result.sessionBytesLimit.toLocaleString() + " session bytes used; " +
        result.previewRequestsUsed.toLocaleString() + " of " + result.previewRequestsLimit.toLocaleString() + " preview requests used.");
    } catch (error) {
      if (!isCurrentPanelRequest(requestId, filePreviewRequestIdRef.current) ||
          !isCurrentFolderScopeRequest(requestedScopeId, activeFolderScopeIdRef.current)) return;
      setFilePreviewNotice("File preview did not run: " + errorMessage(error));
    } finally {
      if (isCurrentPanelRequest(requestId, filePreviewRequestIdRef.current)) setFilePreviewBusyPath(null);
      releaseExclusiveOperation(filePreviewOperationRef);
    }
  }

  async function sharePreviewWithChat() {
    if (!panelMountedRef.current || !filePreview || !folderScope || sharingPreview || busy || pending || !tryAcquireExclusiveOperation(previewShareOperationRef)) return;
    const requestId = ++previewShareRequestIdRef.current;
    const preview = filePreview;
    const requestedScopeId = folderScope.scopeId;
    if (!isCurrentFolderScopeRequest(requestedScopeId, activeFolderScopeIdRef.current)) {
      setFilePreviewNotice("The selected folder changed. Select it again and reopen the preview before sharing.");
      releaseExclusiveOperation(previewShareOperationRef);
      return;
    }
    setSharingPreview(true);
    try {
      const settings = await invoke<unknown>("get_pc_control_settings");
      if (!isCurrentPanelRequest(requestId, previewShareRequestIdRef.current)) return;
      if (!isValidPcControlSettings(settings)) {
        throw new Error("PC Control settings could not be verified.");
      }
      if (!settings.enabled || !settings.filePreviewEnabled) {
        throw new Error("Enable the PC Control master switch and File preview permission again before sharing this excerpt.");
      }
      if (!isCurrentFolderScopeRequest(requestedScopeId, activeFolderScopeIdRef.current)) {
        throw new Error("The selected folder changed while permission was being checked. Select it again and reopen the preview.");
      }
      if (!isCurrentPanelRequest(requestId, previewShareRequestIdRef.current)) return;
      const added = onSharePreview(preview.path, preview.result.content);
      if (!added) {
        throw new Error("The excerpt could not be added. Check the chat notice and available prompt space, then try again.");
      }
      setFilePreviewNotice("The excerpt was added to the chat draft. Review it there; it will not reach the AI until you press Send.");
    } catch (error) {
      if (isCurrentPanelRequest(requestId, previewShareRequestIdRef.current)) setFilePreviewNotice("The excerpt was not shared: " + errorMessage(error));
    } finally {
      if (isCurrentPanelRequest(requestId, previewShareRequestIdRef.current)) setSharingPreview(false);
      releaseExclusiveOperation(previewShareOperationRef);
    }
  }

  async function refreshApplications() {
    if (!panelMountedRef.current || applicationsBusy || !tryAcquireExclusiveOperation(applicationCatalogOperationRef)) return;
    const requestId = ++applicationCatalogRequestIdRef.current;
    applicationSelectionRequestIdRef.current += 1;
    setApplicationsBusy(true);
    setSelectedApplication(null);
    setApplicationsNotice("Checking the operating-system application menu…");
    try {
      const found = await invoke<unknown>("refresh_pc_application_catalog");
      if (!isCurrentPanelRequest(requestId, applicationCatalogRequestIdRef.current)) return;
      if (!isValidDiscoveredApplications(found)) {
        throw new Error("The native application catalog returned invalid data.");
      }
      setApplications(found);
      setApplicationsNotice(found.length
        ? `Found ${found.length} application entries. Select one to prepare an exact launch preview.`
        : "No supported application entries were found on this platform.");
    } catch (error) {
      if (!isCurrentPanelRequest(requestId, applicationCatalogRequestIdRef.current)) return;
      setApplicationsNotice(`Application discovery failed: ${errorMessage(error)}`);
    } finally {
      if (isCurrentPanelRequest(requestId, applicationCatalogRequestIdRef.current)) setApplicationsBusy(false);
      releaseExclusiveOperation(applicationCatalogOperationRef);
    }
  }

  async function selectApplication(application: DiscoveredApplication) {
    if (!panelMountedRef.current || applicationsBusy || busy || pending || !tryAcquireExclusiveOperation(applicationSelectionOperationRef)) return;
    const catalogRequestId = applicationCatalogRequestIdRef.current;
    const selectionRequestId = ++applicationSelectionRequestIdRef.current;
    setSelectedApplication(null);
    setApplicationsNotice(`Verifying "${application.name}" against the current native catalog…`);
    try {
      const resolved = await invoke<unknown>("resolve_pc_application", { applicationId: application.id });
      if (!isCurrentPanelRequest(catalogRequestId, applicationCatalogRequestIdRef.current) ||
          !isCurrentPanelRequest(selectionRequestId, applicationSelectionRequestIdRef.current)) return;
      if (!isValidDiscoveredApplication(resolved) || resolved.id !== application.id ||
          resolved.name !== application.name || resolved.source !== application.source) {
        throw new Error("The native resolver returned a different application entry.");
      }
      setSelectedApplication(resolved);
      setApplicationsNotice(`Selected ${resolved.name}. Preparing a launch still requires the Open applications permission and a separate one-time confirmation.`);
    } catch (error) {
      if (!isCurrentPanelRequest(catalogRequestId, applicationCatalogRequestIdRef.current) ||
          !isCurrentPanelRequest(selectionRequestId, applicationSelectionRequestIdRef.current)) return;
      setSelectedApplication(null);
      setApplicationsNotice(`Selection was rejected: ${errorMessage(error)} Refresh the list and try again.`);
    } finally {
      releaseExclusiveOperation(applicationSelectionOperationRef);
    }
  }

  async function prepareFolder() {
    if (!folderScope) return;
    await prepareRequest(JSON.stringify({ action: "openFolder", arguments: { scopeId: folderScope.scopeId } }), "openFolder");
  }

  async function prepareApplication() {
    if (!selectedApplication) return;
    await prepareRequest(
      JSON.stringify({ action: "openApplication", arguments: { applicationId: selectedApplication.id } }),
      "openApplication",
    );
  }

  async function approvePreview() {
    if (!panelMountedRef.current || !pending || busy || !tryAcquireExclusiveOperation(pcActionOperationRef)) return;
    const current = pending;
    const requestId = ++pcActionRequestIdRef.current;
    setBusy(true);
    setNotice("Recording your confirmation and rechecking the exact request…");
    try {
      const approvalAcknowledgement = await invoke<unknown>("approve_pc_action", { approvalId: current.approvalId });
      if (!isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) return;
      if (!isValidPcActionApprovalAcknowledgement(approvalAcknowledgement)) {
        throw new Error("The native approval service returned an invalid confirmation acknowledgement.");
      }
      const consumed = await invoke<unknown>("execute_approved_pc_action", {
        approvalId: current.approvalId, requestJson: current.requestJson,
      });
      if (!isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) return;
      if (!isSamePcActionPreview(consumed, current.preview)) {
        throw new Error("The native confirmation result did not match the displayed preview.");
      }
      setCompletedPreview({ ...consumed, target: current.preview.target });
      pendingRef.current = null;
      setPending(null);
      setNotice(consumed.action === "openFolder"
        ? "Approved! The selected folder was handed to your operating-system file manager."
        : consumed.action === "openApplication"
          ? "Approved! The selected application was handed to the operating-system launcher."
          : "Approved! The website was handed to your operating-system default browser.");
    } catch (error) {
      await invoke("cancel_pc_action", { approvalId: current.approvalId }).catch(() => undefined);
      if (!isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) return;
      pendingRef.current = null;
      setPending(null);
      setNotice(`The request was not completed: ${errorMessage(error)}. No desktop action was confirmed as launched.`);
    } finally {
      if (isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) setBusy(false);
      releaseExclusiveOperation(pcActionOperationRef);
    }
  }

  async function cancelPreview() {
    if (!panelMountedRef.current || !pending || busy || !tryAcquireExclusiveOperation(pcActionOperationRef)) return;
    const current = pending;
    const requestId = ++pcActionRequestIdRef.current;
    setBusy(true);
    try {
      const cancelled = await invoke<unknown>("cancel_pc_action", { approvalId: current.approvalId });
      if (!isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) return;
      if (!isValidPcActionCancellationResult(cancelled)) {
        throw new Error("The native cancellation service returned an invalid result.");
      }
      setNotice(cancelled
        ? "The pending PC-action preview was cancelled."
        : "The preview was already expired, consumed, or cleared; no pending approval remained to cancel.");
    } catch (error) {
      if (isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) setNotice(`The preview could not be confirmed as cancelled: ${errorMessage(error)}. It will expire automatically.`);
    } finally {
      if (isCurrentPanelRequest(requestId, pcActionRequestIdRef.current)) {
        pendingRef.current = null;
        setPending(null);
        setBusy(false);
      }
      releaseExclusiveOperation(pcActionOperationRef);
    }
  }

  const filteredApplications = applications.filter((application) =>
    `${application.name} ${application.source}`.toLowerCase().includes(applicationSearch.trim().toLowerCase()));

  return (
    <section className="settings-section pc-action-confirmation" id="pc-action-confirmation">
      <div className="settings-section-title">
        <div>
          <h2>Open websites, applications and selected folders</h2>
          <p>Each action requires its own saved permission, exact preview, and separate confirmation.</p>
        </div>
        <span className="settings-symbol" aria-hidden="true">✓</span>
      </div>

      <div className="pc-control-boundary">
        <strong>Only the exact selected folder can be opened</strong>
        <p>Choose a folder through the operating-system picker. midSunday keeps that one canonical folder scope in memory for this session, rechecks it before opening, and sends only that folder to the system file manager. It does not read, search, or modify folder contents. The scope is cleared when the app closes.</p>
      </div>

      <form className="pc-action-request-form" onSubmit={(event) => void prepareWebsite(event)}>
        <label htmlFor="pc-action-website-url">Website address to preview</label>
        <input id="pc-action-website-url" type="url" inputMode="url" autoComplete="off" maxLength={2048}
          placeholder="https://example.com" value={websiteUrl} disabled={busy || Boolean(pending)}
          onChange={(event) => setWebsiteUrl(event.target.value)} required />
        <button type="submit" className="primary-action" disabled={busy || Boolean(pending) || !websiteUrl.trim()}>
          Prepare website preview
        </button>
      </form>

      <div className="pc-folder-picker">
        <div>
          <strong>Choose a folder</strong>
          <p>{folderScope ? folderScope.path : "No folder selected for this session."}</p>
        </div>
        <div className="pc-action-preview-actions">
          <button type="button" className="secondary-action" disabled={busy || Boolean(pending)} onClick={() => void chooseFolder()}>
            {folderScope ? "Choose a different folder" : "Select folder"}
          </button>
          <button type="button" className="primary-action" disabled={busy || Boolean(pending) || !folderScope} onClick={() => void prepareFolder()}>
            Prepare folder preview
          </button>
        </div>
      </div>


      <div className="pc-file-discovery">
        <div><strong>Find files and folders by name</strong>
          <p>Search is limited to the selected session folder. Results contain names, relative paths, entry type and file size only.</p></div>
        <form className="pc-action-request-form" onSubmit={(event) => void searchSelectedFolder(event)}>
          <label htmlFor="pc-file-search-query">Filename contains</label>
          <input id="pc-file-search-query" type="search" value={fileSearchQuery} maxLength={256}
            placeholder="e.g. report or notes" disabled={!folderScope || busy || Boolean(pending) || fileSearchBusy}
            onChange={(event) => setFileSearchQuery(event.target.value)} required />
          <button type="submit" className="primary-action" disabled={!folderScope || !fileSearchQuery.trim() || busy || Boolean(pending) || fileSearchBusy}>
            {fileSearchBusy ? "Searching…" : "Search selected folder"}</button>
        </form>
        <p className="pc-control-notice" role="status">{fileSearchNotice}</p>
        {fileSearchResult && fileSearchResult.entries.length > 0 && <ul className="pc-application-list pc-file-search-results">
          {fileSearchResult.entries.map((entry) => <li key={entry.relativePath}><span>{entry.name}</span>
            <small>{entry.relativePath} · {entry.kind}{entry.sizeBytes === null ? "" : " · " + entry.sizeBytes.toLocaleString() + " bytes"}</small>
            {entry.kind === "file" && <button type="button" className="secondary-action"
              disabled={Boolean(filePreviewBusyPath) || busy || Boolean(pending)}
              onClick={() => void previewSelectedFile(entry.relativePath)}>
              {filePreviewBusyPath === entry.relativePath ? "Previewing…" : "Preview text"}
            </button>}
          </li>)}
        </ul>}
        <p className="pc-control-notice" role="status">{filePreviewNotice}</p>
        {filePreview && <div className="pc-file-preview" aria-label="Selected file text preview">
          <div className="pc-application-catalog-heading">
            <strong>Preview: {filePreview.path}</strong>
            <button type="button" className="secondary-action" disabled={sharingPreview} onClick={() => setFilePreview(null)}>Close preview</button>
          </div>
          <pre>{filePreview.result.content}</pre>
          {filePreview.result.truncated && <p className="settings-footnote">This preview was truncated at the applicable byte limit.</p>}
          <p className="settings-footnote">Display only. This text is not sent to the AI, stored, uploaded, or executed.</p>
          <div className="pc-action-preview-actions">
            <button type="button" className="primary-action" disabled={sharingPreview || busy || Boolean(pending)}
              onClick={() => void sharePreviewWithChat()}>
              {sharingPreview ? "Checking permission…" : "Add excerpt to chat draft"}
            </button>
          </div>
          <p className="settings-footnote">Sharing requires this separate click while File preview permission remains enabled. The excerpt is added to your editable chat draft only; it is sent to the local AI and saved in the conversation only if you later press Send. The excerpt is labelled as untrusted file data.</p>
        </div>}
        {fileSearchResult?.truncated && <p className="settings-footnote">The search reached its safety limit of 500 scanned entries or four directory levels. Refine the filename to narrow results.</p>}
        <p className="settings-footnote">Filename search reads no file contents. A separate File preview permission is required to manually preview allow-listed text files. Each preview is capped at 64 KiB, with a strict 256 KiB aggregate budget and 128-request cap for the app process session. Preview text stays in this panel and is not sent to the AI, persisted, uploaded, or executed. Searches remain bounded to 500 scanned entries and four directory levels; symlinks and special entries are skipped.</p>
      </div>
      <div className="pc-application-catalog">
        <div className="pc-application-catalog-heading">
          <div>
            <strong>Installed application discovery</strong>
            <p>Read-only discovery from the operating-system application menu. midSunday does not inspect executable arguments, run applications, or change system settings.</p>
          </div>
          <button type="button" className="secondary-action" disabled={applicationsBusy || busy || Boolean(pending)} onClick={() => void refreshApplications()}>
            {applicationsBusy ? "Scanning…" : "Refresh application list"}
          </button>
        </div>
        <p className="pc-control-notice" role="status">{applicationsNotice}</p>
        {applications.length > 0 && (
          <>
            <label className="pc-application-search-label" htmlFor="pc-application-search">Search discovered applications</label>
            <input id="pc-application-search" className="pc-application-search" type="search" value={applicationSearch}
              onChange={(event) => setApplicationSearch(event.target.value)} placeholder="Search by application name or source" maxLength={160} />
            {selectedApplication && (
              <div className="pc-application-selected" role="status">
                <strong>Selected for this session: {selectedApplication.name}</strong>
                <span>{selectedApplication.source}</span>
                <small>Selection only — no launch permission or PC action approval has been created.</small>
                <p className="pc-action-preview-warning">Important: an application-menu entry is an OS-managed launch instruction. A Windows shortcut or Linux desktop entry may contain its own target and arguments. midSunday does not certify that target; continue only if you trust this entry and its source.</p>
                <button type="button" className="secondary-action" onClick={() => setSelectedApplication(null)}>Clear selection</button>
                <button type="button" className="primary-action" disabled={busy || Boolean(pending)} onClick={() => void prepareApplication()}>
                  Prepare application launch
                </button>
              </div>
            )}
            {filteredApplications.length > 0 ? (
              <ul className="pc-application-list">
                {filteredApplications.map((application) => (
                  <li key={application.id}>
                    <span>{application.name}</span>
                    <small>{application.source}</small>
                    <button type="button" className="secondary-action" disabled={applicationsBusy || busy || Boolean(pending)}
                      aria-pressed={selectedApplication?.id === application.id}
                      onClick={() => void selectApplication(application)}>
                      {selectedApplication?.id === application.id ? "Selected" : "Select"}
                    </button>
                  </li>
                ))}
              </ul>
            ) : (
              <p className="pc-control-notice">No applications match this search.</p>
            )}
          </>
        )}
        <p className="settings-footnote">Launching is limited to a currently discovered application-menu entry. midSunday accepts no model-supplied executable path, command, or arguments, but the selected OS entry may contain its own launch target or arguments; midSunday does not certify the target executable.</p>
      </div>

      {pending && (
        <div className="pc-action-preview" aria-labelledby="pc-action-preview-title">
          <div className="pc-action-preview-heading">
            <strong id="pc-action-preview-title">Review before confirming</strong>
            <span className="pc-action-risk">Risk tier {pending.preview.riskTier.toUpperCase()}</span>
          </div>
          <dl>
            <div><dt>Action</dt><dd>{pending.preview.title}</dd></div>
            <div><dt>Exact target</dt><dd>{pending.preview.target}</dd></div>
            <div><dt>Network</dt><dd>{pending.preview.usesNetwork ? "The destination may use the internet" : "No network access"}</dd></div>
            <div><dt>Approval window</dt><dd>About {pending.expiresInSeconds} seconds · one use only</dd></div>
          </dl>
          <p className="pc-action-preview-warning">{pending.preview.action === "openApplication"
            ? "Confirming records your consent, rechecks current permissions, consumes this exact preview once, and hands the selected OS launch entry to the operating system. That entry may specify its own target or arguments; midSunday does not certify the target executable. Continue only if you trust this entry."
            : "Confirming records your consent, rechecks current permissions, consumes this exact preview once, and opens only the displayed website or selected folder."}</p>
          <div className="pc-action-preview-actions">
            <button type="button" className="primary-action" disabled={busy} onClick={() => void approvePreview()}>
              {pending.preview.action === "openFolder" ? "Approve and open folder" : pending.preview.action === "openApplication" ? "Approve and open application" : "Approve and open website"}
            </button>
            <button type="button" className="secondary-action" disabled={busy} onClick={() => void cancelPreview()}>Cancel request</button>
          </div>
        </div>
      )}

      {completedPreview && (
        <div className="pc-action-completed" role="status">
          <strong>Native approval check passed</strong>
          <p>{completedPreview.title}: {completedPreview.target}</p>
          <small>The one-use approval was consumed and the exact approved target was handed to the operating system. Website navigation may access the internet; opening a folder does not read its contents.</small>
        </div>
      )}
      <p className="pc-control-notice" role="status" aria-live="polite">{notice}</p>
    </section>
  );
}
