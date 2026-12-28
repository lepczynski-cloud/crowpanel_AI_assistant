# Changelog

All notable project changes are documented here.

## 0.6.5 - LocalAI chat reliability and version display

### Fixed

- Display the release number without the commit suffix on the panel and website. Keep the revision in the build metadata and the unique installer version.
- Ask LocalAI to disable thinking for panel chat requests via request metadata, without changing the model configuration for other clients. Increase the initial output token budget from 180 to 768; retry once at 1536 only when a valid empty completion indicates reasoning or a token limit.
- Read chat responses with a bounded 64 KiB buffer, including HTTP chunked responses. Distinguish invalid JSON, missing choices, empty bodies, token exhaustion and reasoning-only completions from transport errors. Do not speak or display the separate reasoning field.
- Keep the shared API reachable when it returns an HTTP response, mark failed chat or missing models as Check, and recheck `/v1/models` separately after chat transport failures. Preserve the last chat failure until a successful answer or changed settings.
- Add serial chat diagnostics for HTTP status, finish reason, content length and token counts without logging prompt, answer or API key.

### Preserved

- Existing Cloudflare Pages build entrypoint, PlatformIO environment, factory/update manifests, saved settings, audio drivers, device photos, other project links and LocalAI Docker backend.

## 0.6.4 - Restore Cloudflare Pages build entrypoint

### Fixed

- Restored the original Cloudflare Pages build command, `bash scripts/build_pages.sh`.
- Reversed the accidental build-script rename that caused existing Cloudflare deployments to fail before compilation started.
- Kept Cloudflare Pages as the only automatic website and firmware builder; no GitHub Actions or GitHub runners are included.
- Kept browser-installable factory and app-only update firmware generation in the same Cloudflare build.

### Preserved

- Local PlatformIO compilation remains available.
- The LocalAI Docker backend, website, device photos, related-project images and links remain unchanged.

## 0.6.3 - Shared LocalAI backend

### Changed

- Replaced direct Ollama and custom Voice-server calls with one OpenAI-compatible LocalAI API.
- Added direct `/v1/models`, `/v1/chat/completions`, `/v1/audio/transcriptions` and `/v1/audio/speech` support.
- Added one LocalAI host and port, an optional API key, separate chat, STT and TTS model IDs, and an optional TTS voice.
- Added four settings tabs: Wi-Fi, Server, Models and Voice.
- Documented the official LocalAI Docker Compose workflow, shared-server limits, English setup and a separate Polish guide.
- Clarified that this repository targets the 800 x 480 ESP32-S3 product and is not compatible with the 1024 x 600 ESP32-P4 product.
- Added one `VERSION` file shared by firmware, web manifests and release metadata.
- Kept Cloudflare Pages as the only automatic website and firmware builder, with output in `web/`.
- Kept local PlatformIO compilation and upload.
- Updated the website and README while retaining the existing device gallery, project previews, related-project links and author links.

### Fixed

- Kept the established app-only browser update at `0x10000`; normal updates do not rewrite boot components, the partition table or NVS.
- Kept factory installation as a complete merged image at `0x0`.
- Allowed optional STT, TTS, TTS voice, Wi-Fi password and API key fields to be cleared from the touchscreen.
- Kept the saved-settings confirmation visible after a configuration change.
- Removed an unnecessary custom firmware-version HTTP header from LocalAI requests.

### Removed

- Removed the obsolete custom Python, faster-whisper and Piper companion server.
- Removed the old Windows Voice launchers, private virtual-environment workflow, downloaded-model folders and Voice companion archive.
- Removed the old manual Ollama workflow from the primary setup instructions.

### Migration from 0.5.x

- A compatible app-only update preserves Wi-Fi, host, language and the spoken-reply setting when erase is disabled.
- LocalAI uses new defaults for port and model IDs.
- The old Ollama model tag is not migrated automatically because it may not match a LocalAI model ID.

## 0.5.9 - Text editing and updated photos

- Added a visible insertion cursor, touch positioning, navigation arrows and horizontal scrolling.
- Updated device photos and simplified documentation.
- Updated selected runtime dependencies and removed default example server address from public firmware.
- Preserved the display and audio hardware configuration.

## 0.5.8 - Web installer

- Added a minimalist responsive project site, authentic photos and related-project links.
- Added factory/update manifests, binary downloads, Voice companion ZIP and SHA-256 validation.
- Retained original hardware/renderer and updated the application version.
- Raised Voice dependency security floors, added bounded request and WAV validation, moved startup to lifespan, disabled diagnostic WAV saving by default and stopped logging transcript contents.
- Added browser installation documentation.

## 0.5.7 - Reliable Windows Voice launcher

### Fixed

- Fixed the launcher failure caused by `pip uninstall -y av` when PyAV was already absent.
- Removed the unnecessary uninstall command that emitted `WARNING: Skipping av as it is not installed.` on stderr.
- Prevented Windows PowerShell 5.1 from promoting harmless stderr output from successful Python tools to a terminating `NativeCommandError`.
- Added checked native-command wrappers that use the real process exit code for Python, pip, model-download, and environment-creation steps.
- Allowed a partially prepared 0.5.6 private environment to migrate in place instead of deleting and downloading all packages again.
- Delayed the environment-schema marker until the runtime verifier has passed.
- Kept Uvicorn logs from being misclassified as PowerShell failures while preserving its actual exit code.

### Changed

- Updated firmware and Voice service version to 0.5.7.
- Updated the English README, Voice guide, server guide, release notes, and third-party notice.
- Kept fresh Voice environments PyAV-free by installing faster-whisper with `--no-deps`.
- Clarified that a legacy PyAV installation can remain on disk because the PCM compatibility layer shadows it before faster-whisper imports and never loads its native DLLs.

### Preserved

- Stable, non-flickering renderer from 0.5.5.
- Working 16 MHz RGB timing, touch initialization, and backlight sequence.
- Tested `S1=0 / S0=0` MIC & SPK profile.
- Local Ollama, faster-whisper, Piper, Wi-Fi/NVS settings, and the one-click Windows workflow.

## 0.5.6 - PCM-only Voice release candidate

### Fixed

- Added a PCM-only Voice design for Windows systems where App Control blocks PyAV native modules with errors such as `DLL load failed while importing filter`.
- Installed faster-whisper without dependency resolution and added an import-time compatibility layer that prevents the unused PyAV decoder from loading.
- Kept the server's existing `wave` + NumPy decoder for the panel's 16-bit PCM WAV and continued passing a `float32` waveform directly to faster-whisper.
- Added private-environment schema tracking for Voice dependency migrations.
- Removed the misleading environment check that treated PyAV as a critical Voice dependency.
- Reduced repeated dependency repair attempts after runtime verification failures.
- Simplified Uvicorn installation by dropping unnecessary `standard` extras from the required server runtime.

### Changed

- Updated firmware and Voice service version to 0.5.6.
- Kept English as the default STT and answer language.
- Preserved the stable, non-flickering baseline-cost renderer validated in 0.5.5.
- Rewrote README and Voice documentation for a future public release of the redesigned project.
- Reduced the repository package to current source, focused documentation, licenses, and launch scripts.
- Removed historical release-note files, temporary renderer-comparison documents, generated environments, downloaded models, debug recordings, secrets, and build products from the distributable repository ZIP.
- Updated third-party notices to explain that PyAV is not shipped or installed by this project.

### Preserved

- Working 16 MHz RGB timing and touch/backlight initialization.
- Tested `S1=0 / S0=0` MIC & SPK profile.
- Modern dark/cyan touch interface and stable low-cost rendering path.
- On-screen Wi-Fi credentials, server host, Ollama port, Voice port, model, language, and TTS configuration.
- Local Ollama, faster-whisper, Piper, NVS, and one-click Windows launcher behavior.
- Late-start Voice detection without requiring a panel reboot.

## 0.5.5 - Stable baseline-cost renderer

### Fixed

- Eliminated the remaining full-screen flash/shake during touch interaction on the tested panel.
- Restored the rendering-cost model of the stable 0.3.0 implementation while preserving the modern layout.

### Changed

- Replaced expensive DejaVu/Roboto redraws with LovyanGFX bitmap fonts.
- Replaced multi-layer glass controls with one opaque rounded fill and one outline.
- Removed interaction-time gradients, shadows, highlight passes, smooth wide-line effects, experimental framebuffer swapping, and VSYNC waiting.
- Reduced updates to the affected control or service card whenever possible.

## 0.5.1 - Tabbed settings and reduced redraws

- Grouped all local service endpoint settings under the Servers tab.
- Added fixed Wi-Fi, Servers, and Assistant tabs.
- Replaced the language Cycle action with direct English, Polish, and Auto selection.
- Kept only Health, About, and Back in the bottom settings bar.
- Reduced unnecessary full-page redraws for keyboard, language, and TTS interactions.

## 0.5.0 - Stable Voice, English defaults, and on-screen Wi-Fi

- Added editable Wi-Fi SSID and password stored in ESP32 NVS.
- Made English the default speech-recognition and answer language.
- Added independent STT and TTS readiness states.
- Added local Piper startup synthesis self-test.
- Added microphone warm-up, six-second recording, bounded normalization, conservative silence trimming, and recognition retries.
- Added one-click Voice startup and optional desktop shortcut for Windows.
- Fixed the overflowing 68-second HTTP timeout by using a safe 60-second value.
- Allowed Voice to start after the panel without requiring a panel reboot.

## 0.4.1 - Smooth capsule interface

- Added the rounded dark/cyan interface, vector icons, and modern Home/Settings/Quick/About layouts.
- Preserved the known-working display timing and default MIC & SPK path.

## 0.3.0 - Interactive local desk assistant

- Replaced the fixed-prompt demo with a complete touch interface.
- Added Home, Settings, Quick prompts, About, and on-screen keyboard.
- Added persistent host, ports, model, and TTS settings.
- Added direct Ollama integration.
- Added optional microphone recording, local faster-whisper STT, Piper TTS, and WAV playback.
- Restored the original working 16 MHz RGB panel configuration after black-screen testing.

## 0.1.0 - Stage 1 proof of concept

The previous public GitHub release contained a small Arduino sketch with a fixed question, periodic joke requests, hard-coded Wi-Fi/server configuration, and no interactive touch UI, on-screen keyboard, Voice server, TTS, or NVS settings.

