# Licence Review Register

This register tracks licence checks for code, models, voices, and creative assets considered for midSunday. An entry marked "Pending" is not cleared for bundling or commercial distribution.

## Review status definitions
- **Pending:** Not yet reviewed for the exact version/asset.
- **In review:** Licence and terms are being checked.
- **Approved:** Exact item/version reviewed and documented for the intended use.
- **Rejected:** Terms are incompatible or unclear enough that the item will not be used.
- **Re-review required:** Version, asset, licence, or intended use changed.

## Candidate register

| Component / asset | Intended role | Exact version or asset | Status | Notes |
|---|---|---|---|---|
| Tauri 2 | Desktop shell | Not selected | Pending | Review framework and bundled dependency notices |
| Tauri autostart plugin | Optional launch-at-sign-in integration | Tauri plugin v2 Rust and JavaScript packages | In review | Upstream states MIT or MIT/Apache-2.0; verify exact resolved versions and transitive notices before distribution |
| Rust crates | Native backend | Not selected | Pending | Review each crate and transitive dependency |
| CPAL | Native audio input/output device discovery and future capture | 0.18.2 | In review | Upstream is dual-licensed MIT/Apache-2.0; review exact resolved dependency tree and notices before distribution |
| React / TypeScript / Vite | UI and build | Not selected | Pending | Review exact package versions and notices |
| llama.cpp | Local inference runtime | Not selected | Pending | Runtime licence separate from model weights |
| GGUF model weights | Local language model | Not selected | Pending | Review exact model card and redistribution terms |
| Vosk | Speech recognition candidate | Not selected | Pending | Runtime, model, and language asset review |
| whisper.cpp | Speech recognition candidate | Not selected | Pending | Runtime and model asset review |
| Piper | Speech synthesis candidate | Not selected | Pending | Runtime licence and each voice licence separately |
| Kokoro | Speech synthesis candidate | Not selected | Pending | Exact runtime, weights, and voice terms required |
| SQLite | Local database candidate | Not selected | Pending | Review distribution notices and build configuration |
| Character artwork | Companion visuals | Not selected | Pending | Require commercial and redistribution rights |
| Fonts, icons, sounds | UI assets | Not selected | Pending | Record source and attribution per asset |

## Approval checklist
- [ ] Exact version, revision, and source recorded.
- [ ] Full licence or terms archived/referenced.
- [ ] Commercial use permitted.
- [ ] Redistribution/bundling permitted.
- [ ] Attribution and notice requirements recorded.
- [ ] Restrictions and obligations understood.
- [ ] Runtime and usage costs identified.
- [ ] Owner approval obtained where costs or material obligations apply.
- [ ] Third-party notices prepared for the product.
- [ ] Review date and reviewer recorded.

## Important
This register is not legal advice and does not grant permission to use any item. Do not bundle or distribute candidates until their exact terms have been reviewed and the status is updated.


## Initial upstream licence observations (2026-11-23)

These are preliminary source-level observations only. They are not final approvals to bundle exact versions or assets.

| Candidate | Observed upstream licence information | Register status | Remaining review |
|---|---|---|---|
| Tauri | Repository reports Apache-2.0 and MIT licences | In review | Exact crates, plugins, bundled binaries, notices, and versions |
| llama.cpp | Runtime repository licence is MIT | In review | Exact build/dependency tree and model-weight licence separately |
| Qwen3-0.6B | Official model card lists Apache-2.0 | In review | Exact checkpoint, GGUF conversion provenance, quantisation, model card terms |
| whisper.cpp | Repository licence is MIT | In review | Exact build and upstream Whisper model asset terms |
| Vosk | Official model catalogue lists per-model licences, including Apache-2.0 and other terms | Pending per model | Exact language model required; no Urdu model identified in reviewed catalogue |
| Kokoro 82M | Official model card lists Apache-2.0 weights | In review | Exact version, inference code, voice assets, and language-specific rights |
| Piper engine | Current OHF-Voice Piper engine states GPL-3.0-or-later | In review | Distribution obligations and compatibility with intended product licence |
| Piper voices | Rights depend on each voice's data and training lineage | Pending per voice | Inspect each voice MODEL_CARD and full ancestry; do not assume commercial rights |
| SQLite core | Public-domain dedication | In review | Check any wrappers, extensions, and build-time third-party components |

Sources are linked in [Phase 1 feasibility research](docs/PHASE-1-RESEARCH.md). No candidate above is marked Approved. Recheck all information against the exact release and asset at the time of distribution.


### Additional Urdu speech candidates (2026-11-23)

| Candidate | Published terms / status | Decision |
|---|---|---|
| Loudness.ai Urdu Sukhan ASR v1 | Repository lists CC BY-NC 4.0 for code and model | Not eligible for commercial bundling under currently published terms; research comparison only if permitted |
| ubaidngt/whisper-small-ur-en | Model card lists Apache-2.0 | In review; verify base, data provenance, exact weights, and conversion |
| ProximaAI/smol-urdu-tts-v1 | Model page lists Apache-2.0; experimental | In review; verify code, base components, quality, and exact distribution terms |
| mahwizzzz/DeepSpeak-v1 | Model card lists Apache-2.0; separate codec licence applies; model experimental | In review; codec and all dependencies must be cleared separately |
| mahwizzzz/Dia-1.6B-Urdu | Exact model/base terms not fully established in this checkpoint | Pending; do not bundle |
| Mozilla Data Collective Urdu TTS corpora | Commercial data licences available; some listings are high-cost | Not pursued; no purchase without explicit owner approval |

See [Phase 1 feasibility research](docs/PHASE-1-RESEARCH.md) for source links and technical caveats. No Urdu STT/TTS candidate is approved for release.


### Local inference runtime comparison (2026-11-23)

| Candidate | Observed software licence / cost boundary | Register status | Remaining review |
|---|---|---|---|
| llama.cpp | Upstream repository lists MIT; local inference uses the user's hardware and does not require a paid hosted API | In review | Exact release/build, transitive dependencies, Windows packaging, update/security process |
| Ollama | Upstream repository lists MIT; local execution is free; cloud-hosted model usage is separately priced | In review | Exact release/build, bundled dependencies, local/cloud boundary, product redistribution and notices |
| Qwen3.5-0.8B | Official model card lists Apache-2.0 | In review | Exact checkpoint/revision, GGUF conversion provenance, quantisation source, model-card terms and redistribution |

The software runtime licence does not grant rights to model weights or converted model files. Cloud pricing and terms can change; re-check before any optional cloud integration.
