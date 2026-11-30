import { useEffect, useRef, useState, type FormEvent } from "react";
import { invoke } from "@tauri-apps/api/core";

type PcActionPreview = {
  action: "openWebsite" | "openApplication" | "openFolder";
  title: string;
  target: string;
  riskTier: "t1" | "t2";
  usesNetwork: boolean;
};

type PreparedPcAction = {
  approvalId: string;
  preview: PcActionPreview;
  expiresInSeconds: number;
};

type PendingApproval = PreparedPcAction & { requestJson: string };

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error);
}

export function PcActionConfirmationPanel() {
  const [websiteUrl, setWebsiteUrl] = useState("");
  const [pending, setPending] = useState<PendingApproval | null>(null);
  const [busy, setBusy] = useState(false);
  const [notice, setNotice] = useState("This test flow is available only when Open websites is enabled and saved in PC Control permissions.");
  const [completedPreview, setCompletedPreview] = useState<PcActionPreview | null>(null);
  const pendingRef = useRef<PendingApproval | null>(null);

  useEffect(() => {
    pendingRef.current = pending;
  }, [pending]);

  useEffect(() => () => {
    const current = pendingRef.current;
    if (current) void invoke("cancel_pc_action", { approvalId: current.approvalId }).catch(() => undefined);
  }, []);

  async function preparePreview(event: FormEvent<HTMLFormElement>) {
    event.preventDefault();
    if (busy || pending) return;
    const url = websiteUrl.trim();
    if (!url) return;
    setBusy(true);
    setCompletedPreview(null);
    setNotice("Checking the website request against your saved native permissions…");
    const requestJson = JSON.stringify({ action: "openWebsite", arguments: { url } });
    try {
      const prepared = await invoke<PreparedPcAction>("prepare_pc_action", { requestJson });
      if (!prepared || typeof prepared.approvalId !== "string" || !/^[a-f0-9]{64}$/.test(prepared.approvalId) ||
          !prepared.preview || prepared.preview.action !== "openWebsite" ||
          typeof prepared.preview.target !== "string" || typeof prepared.preview.usesNetwork !== "boolean") {
        throw new Error("The native approval service returned an invalid preview.");
      }
      setPending({ ...prepared, requestJson });
      setNotice(`Review this exact destination. The preview expires in about ${prepared.expiresInSeconds} seconds.`);
    } catch (error) {
      setNotice(`Could not prepare this request: ${errorMessage(error)}`);
    } finally {
      setBusy(false);
    }
  }

  async function approvePreview() {
    if (!pending || busy) return;
    const current = pending;
    setBusy(true);
    setNotice("Recording your confirmation and rechecking the exact request…");
    try {
      await invoke("approve_pc_action", { approvalId: current.approvalId });
      const consumed = await invoke<PcActionPreview>("execute_approved_pc_action", {
        approvalId: current.approvalId,
        requestJson: current.requestJson,
      });
      if (!consumed || consumed.action !== current.preview.action || consumed.target !== current.preview.target ||
          consumed.usesNetwork !== current.preview.usesNetwork) {
        throw new Error("The native confirmation result did not match the displayed preview.");
      }
      setCompletedPreview(consumed);
      setPending(null);
      setNotice("Approved! The website was handed to your operating-system default browser.");
    } catch (error) {
      await invoke("cancel_pc_action", { approvalId: current.approvalId }).catch(() => undefined);
      setPending(null);
      setNotice(`The request was not completed: ${errorMessage(error)}. No desktop action was run.`);
    } finally {
      setBusy(false);
    }
  }

  async function cancelPreview() {
    if (!pending || busy) return;
    const current = pending;
    setBusy(true);
    try {
      await invoke("cancel_pc_action", { approvalId: current.approvalId });
      setNotice("The pending website preview was cancelled.");
    } catch (error) {
      setNotice(`The preview could not be confirmed as cancelled: ${errorMessage(error)}. It will expire automatically.`);
    } finally {
      setPending(null);
      setBusy(false);
    }
  }

  return (
    <section className="settings-section pc-action-confirmation" id="pc-action-confirmation">
      <div className="settings-section-title">
        <div>
          <h2>Open a website</h2>
          <p>Review the exact destination and explicitly approve before midSunday asks your operating system to open it in the default browser.</p>
        </div>
        <span className="settings-symbol" aria-hidden="true">✓</span>
      </div>

      <div className="pc-control-boundary">
        <strong>Website access requires your confirmation</strong>
        <p>After you approve, midSunday hands the validated HTTP(S) address to your operating system’s default browser. The browser may connect to the website. midSunday does not fetch the page itself. Application and folder actions remain unavailable until their dedicated native selection and scope controls are ready.</p>
      </div>

      <form className="pc-action-request-form" onSubmit={(event) => void preparePreview(event)}>
        <label htmlFor="pc-action-website-url">Website address to preview</label>
        <input
          id="pc-action-website-url"
          type="url"
          inputMode="url"
          autoComplete="off"
          maxLength={2048}
          placeholder="https://example.com"
          value={websiteUrl}
          disabled={busy || Boolean(pending)}
          onChange={(event) => setWebsiteUrl(event.target.value)}
          required
        />
        <button type="submit" className="primary-action" disabled={busy || Boolean(pending) || !websiteUrl.trim()}>
          {busy && !pending ? "Preparing preview…" : "Prepare website preview"}
        </button>
      </form>

      {pending && (
        <div className="pc-action-preview" aria-labelledby="pc-action-preview-title">
          <div className="pc-action-preview-heading">
            <strong id="pc-action-preview-title">Review before confirming</strong>
            <span className="pc-action-risk">Risk tier {pending.preview.riskTier.toUpperCase()}</span>
          </div>
          <dl>
            <div><dt>Action</dt><dd>{pending.preview.title}</dd></div>
            <div><dt>Exact destination</dt><dd>{pending.preview.target}</dd></div>
            <div><dt>Network</dt><dd>{pending.preview.usesNetwork ? "The destination may use the internet" : "No network access"}</dd></div>
            <div><dt>Approval window</dt><dd>About {pending.expiresInSeconds} seconds · one use only</dd></div>
          </dl>
          <p className="pc-action-preview-warning">Confirming records your consent, rechecks current permissions, consumes this exact preview once, and opens the URL in your default browser.</p>
          <div className="pc-action-preview-actions">
            <button type="button" className="primary-action" disabled={busy} onClick={() => void approvePreview()}>Approve and open website</button>
            <button type="button" className="secondary-action" disabled={busy} onClick={() => void cancelPreview()}>Cancel request</button>
          </div>
        </div>
      )}

      {completedPreview && (
        <div className="pc-action-completed" role="status">
          <strong>Native approval check passed</strong>
          <p>{completedPreview.title}: {completedPreview.target}</p>
          <small>The one-use approval was consumed. The operating system was asked to open this exact URL; your browser controls any subsequent network connection.</small>
        </div>
      )}

      <p className="pc-control-notice" role="status" aria-live="polite">{notice}</p>
    </section>
  );
}
