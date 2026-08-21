# 0.5.7 - Stable local assistant and reliable Windows Voice launcher

Version 0.5.7 is the GitHub-ready release of Local Desk AI Assistant.

It preserves the stable, non-flickering renderer validated in 0.5.5 and fixes the remaining Windows Voice startup failure found in the 0.5.6 release candidate.

## Highlights

- Modern stable touch interface with camera-safe diagnostics.
- Local Ollama text generation.
- Optional local faster-whisper speech recognition.
- Optional local Piper spoken replies.
- On-screen Wi-Fi, server, port, model, language, and TTS configuration.
- English recognition and answers by default.
- One-click on-demand Voice startup for Windows.
- PCM-only speech path that does not require PyAV or a Windows App Control exception.
- Clean CLion/PlatformIO repository structure and focused English documentation.

## Windows Voice launcher fix

The 0.5.6 launcher installed the intended PCM-only runtime correctly, but then ran an unnecessary cleanup command:

```powershell
python -m pip uninstall -y av
```

When PyAV was already absent, pip exited successfully while writing this warning to stderr:

```text
WARNING: Skipping av as it is not installed.
```

Windows PowerShell 5.1 could promote that harmless warning to a terminating `NativeCommandError` because the script used strict PowerShell error handling.

Version 0.5.7:

- removes the unnecessary uninstall command,
- evaluates native Python tools by their real process exit code,
- keeps strict failure handling for PowerShell cmdlets,
- updates a partial 0.5.6 environment in place,
- verifies STT and TTS before Uvicorn starts,
- writes the environment schema only after verification passes.

Fresh environments remain PyAV-free. A legacy PyAV installation can remain on disk because the in-memory compatibility layer shadows it before faster-whisper imports and never loads its native DLLs.

## Display stability

The firmware preserves the hardware-tested renderer from 0.5.5. No experimental framebuffer, VSYNC, font, drawing-cost, RGB timing, touch, backlight, or audio-profile changes are introduced in this release.

## Hardware baseline

```text
S1 = 0
S0 = 0
Mode = MIC & SPK
Pixel clock = 16 MHz
Horizontal timing = 40 / 48 / 13
Vertical timing = 1 / 31 / 13
Default target = crowpanel_v12_local_ai
```

## Upgrade

For the Voice fix alone, replace the project folder and double-click:

```text
START_VOICE_SERVER.cmd
```

The launcher can repair the partially prepared 0.5.6 private environment in place. A manual clean rebuild is optional:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\server\start_voice_server.ps1 -Rebuild
```

To keep the panel version number aligned with the release, upload without erasing NVS:

```powershell
pio run -e crowpanel_v12_local_ai -t upload
```

This preserves Wi-Fi credentials, server settings, model selection, language, and TTS state.
