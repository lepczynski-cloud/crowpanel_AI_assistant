# Third-party notices

This repository does not include third-party Python wheels, PlatformIO packages, or model files. They are downloaded from their upstream sources when the user builds the firmware or starts optional Voice features. Every component remains subject to its upstream license.

## Firmware dependencies

- **LovyanGFX** — FreeBSD-style license.
- **ArduinoJson** — MIT License.
- **Arduino-ESP32 and the PlatformIO Espressif32 platform** — upstream component licenses apply.

## Website and build tools

- **ESP Web Tools 10.4.0** - upstream open-source license; loaded from unpkg only when the user enables browser flashing.
- **PlatformIO Core and esptool** - upstream licenses apply.
- Device photographs and project previews are supplied by the project author.

## Optional Voice dependencies

- **faster-whisper** — MIT License.
- **CTranslate2** — MIT License.
- **Tokenizers, ONNX Runtime, NumPy, Requests, FastAPI, Uvicorn, and Hugging Face Hub** — their respective upstream licenses apply.
- **Piper (`piper-tts`)** — GPL-3.0-or-later. The optional source in `server/` is therefore distributed under GPL-3.0-or-later.

## PyAV note

PyAV is not included or required by Local Desk AI 0.5.8, and fresh Voice environments do not install it. If a legacy private environment already contains PyAV, the compatibility layer shadows it before faster-whisper imports, so its native DLLs are not loaded. faster-whisper normally lists PyAV for generic media decoding, but this project accepts only the panel's fixed PCM WAV format and decodes that data with Python `wave` and NumPy before transcription.

## Downloaded models

- **Systran/faster-whisper-small** — downloaded on first Voice setup. Review the model repository and source-model notices before redistributing it.
- **Piper `en_US-lessac-medium`** — downloaded on first TTS setup. Review the voice model card and license before redistributing it.

## Excluded generated content

The release ZIP intentionally excludes:

- `include/secrets.h`,
- `.pio` build products,
- `server/.venv`,
- downloaded models,
- debug WAV files,
- temporary and cache files.
