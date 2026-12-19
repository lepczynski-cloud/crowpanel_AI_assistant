# Local Desk AI Voice Server

This optional foreground service provides fully local speech-to-text and text-to-speech. Typed and Quick prompts do not require it; the panel communicates directly with Ollama for text generation.

## Start on Windows

From the project root, double-click:

```text
START_VOICE_SERVER.cmd
```

The launcher automatically:

1. finds Python 3.10-3.13,
2. creates a private `server/.venv`,
3. installs the required runtime packages,
4. installs faster-whisper without the unused PyAV media decoder,
5. validates CTranslate2, faster-whisper, Piper, FastAPI, and Uvicorn,
6. downloads the local Whisper model and English Piper voice when missing,
7. preloads STT and TTS,
8. validates a real Piper WAV,
9. starts Uvicorn on port `8080`.

Keep the Voice and Ollama ports restricted to your trusted LAN or panel IP; the APIs do not authenticate clients or encrypt local traffic. Nothing is installed as a permanent Windows service. Close the console or press `Ctrl+C` to stop it.

Create an optional desktop shortcut by running once:

```text
CREATE_VOICE_SERVER_SHORTCUT.cmd
```

## Windows App Control fix

faster-whisper normally imports PyAV at module import time. PyAV is intended for generic media-file decoding, but the panel always sends a known uncompressed format: 16-bit mono PCM WAV.

Version 0.5.7 therefore:

- omits PyAV from the private environment,
- installs faster-whisper with `--no-deps` after explicitly installing its required inference dependencies,
- registers a small in-memory `av` placeholder before importing faster-whisper,
- decodes the panel WAV with Python `wave` and NumPy,
- passes a `float32` waveform directly to faster-whisper.

The placeholder is not an audio decoder. If generic PyAV decoding is accidentally requested, it fails with a clear message. No Windows App Control exception is required for the blocked `av.filter`/PyAV DLL issue.

## PowerShell launcher fix

The 0.5.6 release candidate ran this cleanup command after a successful installation:

```powershell
python -m pip uninstall -y av
```

When PyAV was already absent, pip exited successfully but printed `WARNING: Skipping av as it is not installed.` on stderr. Windows PowerShell 5.1 could convert that warning into a terminating `NativeCommandError` because the launcher used strict PowerShell error handling.

Version 0.5.7 removes the unnecessary uninstall command. Native Python tools are now judged by their process exit code, while PowerShell cmdlets remain under strict error handling. A partial 0.5.6 environment is updated in place and does not require deleting downloaded models.

## Default configuration

Persistent settings are in `voice_server.config.ps1`:

```text
Ollama URL             http://127.0.0.1:11434
Listen address         0.0.0.0:8080
Whisper model          Systran/faster-whisper-small
Device                 CPU
Compute type           int8
Recognition language   English (en)
Beam size              5
VAD                     disabled
Normalization           enabled
Silence trim            enabled
Auto-language retry     enabled
Piper voice             en_US-lessac-medium
```

## Endpoints

```text
GET  /health          STT/TTS/model/decoder readiness
POST /api/stt         raw 16-bit PCM WAV -> JSON transcript
POST /api/tts         {"text":"..."} -> audio/wav
POST /api/generate    optional Ollama-compatible proxy
```

## Recognition pipeline

1. validate the WAV container,
2. decode PCM with `wave` and NumPy,
3. convert to mono and 16 kHz when needed,
4. remove DC offset,
5. estimate the noise floor,
6. trim silence conservatively,
7. apply bounded normalization,
8. add short edge padding,
9. transcribe with beam search,
10. retry automatic language detection when appropriate,
11. retry untrimmed input when trimming produced no text,
12. use a guarded relaxed no-speech pass only when the waveform contains measurable audio.

## Diagnostics

Diagnostic recording is off by default. Set `SaveLastWav = "true"` in `voice_server.config.ps1` and restart to temporarily save the most recent valid request as:

```text
debug/last_stt.wav
```

The console reports audio format, duration, peak, RMS, preprocessing decisions, language attempts, and transcript length. Disable diagnostic capture and delete the WAV when finished.

## Manual rebuild

The launcher updates older or partially prepared environments in place. For a manual clean rebuild, run from PowerShell in the project root:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\server\start_voice_server.ps1 -Rebuild
```

Downloaded models are stored outside `.venv`, so rebuilding the Python environment does not delete them.

## License

The source in `server/` is GPL-3.0-or-later; see `LICENSE`. Downloaded packages and models retain their upstream licenses.
