import { useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";

type PcActionKind = "openWebsite" | "openApplication" | "openFolder";
type PcControlSettings = {
  schemaVersion: number;
  enabled: boolean;
  allowedActions: PcActionKind[];
  fileDiscoveryEnabled: boolean;
  filePreviewEnabled: boolean;
};

const DEFAULT_SETTINGS: PcControlSettings = {
  schemaVersion: 1,
  enabled: false,
  allowedActions: [],
  fileDiscoveryEnabled: false,
  filePreviewEnabled: false,
};

const ACTIONS: {
  id: PcActionKind;
  title: string;
  description: string;
  detail: string;
}[] = [
  {
    id: "openWebsite",
    title: "Open websites",
    description: "Allow midSunday to request opening a validated HTTP or HTTPS address in your default browser.",
    detail: "Uses the internet. Only web addresses that pass native validation are eligible.",
  },
  {
    id: "openApplication",
    title: "Open applications",
    description: "Allow midSunday to request opening an application discovered in the operating-system application menu.",
    detail: "Uses the operating-system launcher for the selected catalogue entry. No executable path, command, or arguments are accepted from the AI.",
  },
  {
    id: "openFolder",
    title: "Open selected folders",
    description: "Allow midSunday to request opening a folder that you have explicitly selected and scoped.",
    detail: "Does not grant general file-system access or unrestricted path browsing.",
  },
];

function normalizeSettings(value: PcControlSettings): PcControlSettings {
  if (!value || typeof value !== "object" || value.schemaVersion !== 1 ||
      typeof value.enabled !== "boolean" || !Array.isArray(value.allowedActions) ||
      (value.fileDiscoveryEnabled !== undefined && typeof value.fileDiscoveryEnabled !== "boolean") ||
      (value.filePreviewEnabled !== undefined && typeof value.filePreviewEnabled !== "boolean")) {
    throw new Error("The saved PC Control settings have an unsupported format.");
  }
  const allowed = new Set<PcActionKind>(["openWebsite", "openApplication", "openFolder"]);
  const actions = value.allowedActions.filter(
    (action): action is PcActionKind => typeof action === "string" && allowed.has(action as PcActionKind),
  );
  return { schemaVersion: 1, enabled: value.enabled, allowedActions: [...new Set(actions)], fileDiscoveryEnabled: value.fileDiscoveryEnabled === true, filePreviewEnabled: value.filePreviewEnabled === true };
}

export function PcControlSettingsPanel() {
  const [settings, setSettings] = useState<PcControlSettings>(DEFAULT_SETTINGS);
  const [savedSnapshot, setSavedSnapshot] = useState(JSON.stringify(DEFAULT_SETTINGS));
  const [loading, setLoading] = useState(true);
  const [loadFailed, setLoadFailed] = useState(false);
  const [saving, setSaving] = useState(false);
  const [notice, setNotice] = useState("Loading your device-local PC Control permissions…");
  const [loadAttempt, setLoadAttempt] = useState(0);

  useEffect(() => {
    let active = true;
    setLoading(true);
    setLoadFailed(false);
    setNotice("Loading your device-local PC Control permissions…");
    invoke<PcControlSettings>("get_pc_control_settings")
      .then((value) => {
        const normalized = normalizeSettings(value);
        if (!active) return;
        setSettings(normalized);
        setSavedSnapshot(JSON.stringify(normalized));
        setNotice("Permissions loaded from this device.");
      })
      .catch((error: unknown) => {
        if (!active) return;
        setLoadFailed(true);
        setNotice(`Could not load PC Control permissions: ${error instanceof Error ? error.message : String(error)}`);
      })
      .finally(() => {
        if (active) setLoading(false);
      });
    return () => { active = false; };
  }, [loadAttempt]);

  const changed = JSON.stringify(settings) !== savedSnapshot;

  async function saveSettings() {
    if (loading || loadFailed || saving || !changed) return;
    setSaving(true);
    setNotice("Saving PC Control permissions…");
    try {
      const saved = normalizeSettings(await invoke<PcControlSettings>("save_pc_control_settings", { value: settings }));
      setSettings(saved);
      setSavedSnapshot(JSON.stringify(saved));
      setNotice("PC Control permissions saved on this device. Pending approvals have been invalidated.");
    } catch (error) {
      setNotice(`Could not save PC Control permissions: ${error instanceof Error ? error.message : String(error)}`);
    } finally {
      setSaving(false);
    }
  }

  function toggleAction(action: PcActionKind) {
    setSettings((current) => ({
      ...current,
      allowedActions: current.allowedActions.includes(action)
        ? current.allowedActions.filter((item) => item !== action)
        : [...current.allowedActions, action],
    }));
  }

  return (
    <section className="settings-section pc-control-settings" id="pc-control-settings">
      <div className="settings-section-title">
        <div>
          <h2>PC Control permissions</h2>
          <p>Choose which narrowly defined actions midSunday may request. Every permission starts off.</p>
        </div>
        <span className="settings-symbol" aria-hidden="true">⌘</span>
      </div>

      <div className="pc-control-boundary">
        <strong>Permission is not automatic execution</strong>
        <p>These switches only save your preferences. They do not let the AI run terminal commands or scripts, and they do not execute an action. A separate, one-time confirmation will be required for each future action. Application launching is limited to entries discovered in the current native application catalogue.</p>
      </div>

      {loading ? (
        <p className="pc-control-notice" role="status">{notice}</p>
      ) : loadFailed ? (
        <div className="pc-control-load-error">
          <p className="pc-control-notice" role="alert">{notice}</p>
          <button type="button" className="secondary-action" onClick={() => setLoadAttempt((attempt) => attempt + 1)}>Retry loading permissions</button>
        </div>
      ) : (
        <>
          <div className="voice-privacy-card pc-control-master">
            <div className="voice-privacy-card-copy">
              <strong>Master PC Control permission</strong>
              <p>When off, no PC action is permitted, even if individual action preferences remain selected below.</p>
            </div>
            <button
              type="button"
              role="switch"
              aria-label="Master PC Control permission"
              aria-checked={settings.enabled}
              disabled={saving}
              className={settings.enabled ? "toggle on" : "toggle"}
              onClick={() => setSettings((current) => ({ ...current, enabled: !current.enabled }))}
            ><i /></button>
          </div>

          <div className={settings.enabled ? "pc-control-action" : "pc-control-action disabled"}>
            <div className="pc-control-action-copy">
              <strong>File discovery (selected folder only)</strong>
              <p>Allow manual, filename-only search inside the one folder you select for this app session.</p>
              <small>Returns relative names and basic file/folder metadata only. No file contents are opened, read, indexed, changed, or uploaded.</small>
            </div>
            <button type="button" role="switch" aria-label="Allow filename-only file discovery"
              aria-checked={settings.fileDiscoveryEnabled} disabled={!settings.enabled || saving}
              className={settings.fileDiscoveryEnabled ? "toggle on" : "toggle"}
              onClick={() => setSettings((current) => ({ ...current, fileDiscoveryEnabled: !current.fileDiscoveryEnabled }))}><i /></button>
          </div>
          <div className={settings.enabled ? "pc-control-action" : "pc-control-action disabled"}>
            <div className="pc-control-action-copy">
              <strong>File preview (manual, selected folder only)</strong>
              <p>Allow you to open a text-only preview of an individual file after selecting it. Each file is limited to 64 KiB and all previews together are capped at 256 KiB per app session.</p>
              <small>Only approved text extensions are supported. Previewed text stays in the app UI; it is not sent to the AI, saved, uploaded, or executed. You must select a folder again after restarting midSunday.</small>
            </div>
            <button type="button" role="switch" aria-label="Allow manual text file preview"
              aria-checked={settings.filePreviewEnabled} disabled={!settings.enabled || saving}
              className={settings.filePreviewEnabled ? "toggle on" : "toggle"}
              onClick={() => setSettings((current) => ({ ...current, filePreviewEnabled: !current.filePreviewEnabled }))}><i /></button>
          </div>
          <div className="pc-control-action-list">
            {ACTIONS.map((action) => {
              const checked = settings.allowedActions.includes(action.id);
              return (
                <div className={settings.enabled ? "pc-control-action" : "pc-control-action disabled"} key={action.id}>
                  <div className="pc-control-action-copy">
                    <strong>{action.title}</strong>
                    <p>{action.description}</p>
                    <small>{action.detail}</small>
                  </div>
                  <button
                    type="button"
                    role="switch"
                    aria-label={`Allow ${action.title.toLowerCase()}`}
                    aria-checked={checked}
                    disabled={!settings.enabled || saving}
                    className={checked ? "toggle on" : "toggle"}
                    onClick={() => toggleAction(action.id)}
                  ><i /></button>
                </div>
              );
            })}
          </div>

          <div className="pc-control-save-row">
            <p className="pc-control-notice" role="status">{notice}</p>
            <button type="button" className="primary-action" onClick={() => void saveSettings()} disabled={!changed || saving}>
              {saving ? "Saving…" : "Save PC Control permissions"}
            </button>
          </div>
          <p className="settings-footnote">Changes remain drafts until you save them. Saving any permission change invalidates pending PC-action approvals. You can leave the master switch and every action off.</p>
        </>
      )}
    </section>
  );
}
