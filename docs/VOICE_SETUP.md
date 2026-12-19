# Local Voice setup

Voice is optional and fully local. Ollama generates the answer; the foreground Voice server adds speech recognition and optional spoken playback.

## Hardware mode

Use the tested switch position:

```text
S1 = 0
S0 = 0
Mode = MIC & SPK
```

Use the normal PlatformIO environment:

```text
crowpanel_v12_local_ai
```

Do not select the PDM diagnostic target when the normal microphone works in this mode.

## One-click startup

Double-click from the project root:

```text
START_VOICE_SERVER.cmd
```

No terminal commands, folder changes, virtual-environment activation, or copied environment variables are required.

On first use the launcher needs internet access to install Python packages and download:

```text
Systran/faster-whisper-small
en_US-lessac-medium Piper voice
```

Later STT and TTS run locally. Ollama must still be running for AI answers.

For an in-place update from 0.5.6, replace the project files and run the launcher normally; the partial `.venv` is repaired without the failed uninstall step. For a new project folder, copy `server/models` from the old folder if you want to avoid downloading the models again.

Wait for:

```text
[OK] Local Voice runtime is ready.
[Local Desk AI] faster-whisper is ready.
[Local Desk AI] Piper TTS is ready.
INFO: Application startup complete.
```

The server may be started before or after the panel. Tap Voice again after startup; firmware performs a new health check without requiring a panel reboot.

## Windows App Control

Version 0.5.7 does not install PyAV in a fresh environment and does not import a legacy PyAV installation. The panel sends fixed 16-bit PCM WAV, which the server decodes with the standard `wave` module and NumPy before passing the waveform to faster-whisper.

This avoids failures such as:

```text
ImportError: DLL load failed while importing filter: application control policy blocked this file
```

Do not disable Windows App Control to solve this specific error. The generic PyAV decoder is not required by this project.

If an older or partially prepared private environment is present, the launcher updates it in place. Version 0.5.7 also removes the 0.5.6 cleanup step that could stop on the harmless pip warning `Skipping av as it is not installed.` A manual clean rebuild remains available:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\server\start_voice_server.ps1 -Rebuild
```

## Panel settings

Under **Settings > Servers**:

```text
Server host       local computer IP
Local AI port     11434
Voice port        8080
```

Under **Settings > Assistant**:

```text
Ollama model      an installed model name
Reply language    English, Polish, or Auto
Spoken reply      Enabled or Disabled
```

English is the default recognition and answer language.

## Health checks

From the Voice computer:

```text
http://127.0.0.1:8080/health
```

From another LAN device:

```text
http://YOUR-PC-IP:8080/health
```

The response reports separate STT and TTS readiness plus PCM-decoder status.

If the LAN URL is blocked, allow inbound TCP port `8080` for the Private network profile.

## Recognition reliability

Speak after the start cue and finish within six seconds. The firmware warms the microphone before recording and sends audio-level diagnostics.

Diagnostic WAV capture is disabled by default. Temporarily set `SaveLastWav = "true"` in `server/voice_server.config.ps1`, restart Voice and reproduce the failed recognition attempt. Then play:

```text
server/debug/last_stt.wav
```

Interpretation:

```text
Clear speech, empty text    inspect language/model attempt diagnostics
Very quiet speech           move closer or reduce ambient noise
Silence                     verify S1=0/S0=0 and the normal build
Distorted/noisy audio       verify the selected I2S/PDM profile
```

The console line beginning with `STT audio stats:` contains peak, RMS, gain, trimming, and recognition attempts. Turn off diagnostic capture and delete the recorded WAV after troubleshooting.

## TTS

Spoken playback is independent from STT. If Piper fails:

- the recognized prompt remains valid,
- Ollama still generates the answer,
- the text answer stays visible,
- only spoken playback is marked unavailable.

Keep Spoken reply disabled while diagnosing STT. Enable it after the launcher reports `Piper TTS is ready.`

## Stop Voice

Close the launcher window or press `Ctrl+C`. No background service remains installed and model memory is released.

## Desktop shortcut

Run once:

```text
CREATE_VOICE_SERVER_SHORTCUT.cmd
```

Then start Voice from the `Local Desk AI Voice Server` shortcut on the desktop.
