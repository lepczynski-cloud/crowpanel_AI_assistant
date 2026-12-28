# Local Desk AI Assistant

Local Desk AI Assistant is a local-first touchscreen assistant for the **Elecrow CrowPanel Advance 7-inch ESP32-S3, 800 x 480**. It is created and maintained by **lepczynski-cloud**. The panel is a lightweight client. Chat, speech recognition and optional text-to-speech run on a shared [LocalAI](https://localai.io/) service in your own network.

[![Local Desk AI Assistant running on the real CrowPanel](web/assets/local-desk-ai.webp)](https://github.com/lepczynski-cloud/crowpanel_AI_assistant)

**A private AI companion for your desk.** One LocalAI server can serve this panel, the [Elecrow Local AI Camera Assistant](https://github.com/lepczynski-cloud/Elecrow-Local-AI-Camera-Assistant), and other clients that use compatible OpenAI-style API routes.

- [Project source on GitHub](https://github.com/lepczynski-cloud/crowpanel_AI_assistant)
- [Browser installation and binary downloads](docs/WEB_INSTALL.md)
- [Project website](https://local-desk-ai.lepczynski.it/)
- [LocalAI Docker setup](docs/LOCALAI_DOCKER_SETUP.md)
- [Detailed Polish setup](docs/POLISH_SETUP.md)

> This repository targets the ESP32-S3 product only. Do not flash this firmware to the similarly named ESP32-P4 panel.

## Release 0.6.5

This release fixes empty chat completions with reasoning-capable LocalAI models, separates chat errors from API reachability, and displays only the release number on the panel and website.

- requests a concise, non-thinking chat response with a 768-token budget; retries once at 1536 tokens only for an empty completion with evidence of a token limit or reasoning;
- shows `Check` instead of `Offline` when the API responds but chat fails; Health checks the model list and does not erase the last generation failure;
- keeps `bash scripts/build_pages.sh` for automatic Cloudflare website and firmware builds;
- one LocalAI address and optional API key for chat, STT and TTS;
- official LocalAI Docker Compose setup as the primary installation path;
- English-first voice example and a separate Polish guide;
- browser installation and automatic Cloudflare Pages firmware builds;
- normal browser updates write only the application at `0x10000` and preserve NVS when erase is disabled;
- local PlatformIO builds remain available;
- Cloudflare Pages remains the only automated build and publication path.

See [CHANGELOG.md](CHANGELOG.md) for the complete release history.

## Device gallery

| Settings | Startup |
| :---: | :---: |
| [![Assistant settings](web/assets/local-desk-ai-settings.webp)](web/assets/local-desk-ai-settings.webp) | [![Local Desk AI startup](web/assets/local-desk-ai-startup.webp)](web/assets/local-desk-ai-startup.webp) |

## Supported hardware

### Supported target

[Elecrow CrowPanel Advance 7-inch HMI ESP32 AI Display](https://www.elecrow.com/crowpanel-advance-7-hmi-esp32-ai-display-800x480-ai-ips-touch-screen.html)

- ESP32-S3;
- 7-inch 800 x 480 IPS RGB display;
- 16 MB flash profile and PSRAM;
- GT911 touch controller;
- built-in microphone and speaker path;
- default CrowPanel V1.2-compatible startup sequence.

Check the product label and board revision before flashing. Alternate S3 touch and microphone PlatformIO environments are included for compatible revisions.

### Not compatible

[Elecrow CrowPanel Advanced 7-inch ESP32-P4 HMI AI Display](https://www.elecrow.com/crowpanel-advanced-7inch-esp32-p4-hmi-ai-display-1024x600-ips-touch-screen-with-wifi-6-compatible-with-arduino-lvgl-micropython.html)

The P4 product uses a different SoC, 1024 x 600 display, wireless architecture and board support package. It requires separate firmware and will be handled in a separate repository. Do not install this S3 build on the P4 panel.

## Install without a development environment

Connect the supported S3 panel with a USB data cable and open the [project website](https://local-desk-ai.lepczynski.it/) in desktop Chrome or Edge over HTTPS.

- **Factory installation** writes the complete merged image at `0x0`. Use it for a new panel, recovery or a deliberate clean start. It resets saved settings.
- **Update firmware** writes only the application at `0x10000`. Use it with an existing compatible installation and leave **Erase device** disabled to keep Wi-Fi, LocalAI, model and language settings.

Ready-to-flash binaries, SHA-256 checksums and build metadata are generated together with the website. No Arduino IDE, PlatformIO or local compilation is needed for browser installation.

See [step-by-step browser installation and recovery](docs/WEB_INSTALL.md). For alternate touch or microphone profiles, use a local PlatformIO build.

## Main features

- modern dark/cyan touch interface with rounded controls;
- stable low-cost renderer verified on the target panel;
- animated startup diagnostics without full-screen interaction flicker;
- camera-safe Home screen with version, Wi-Fi, LocalAI and optional voice status;
- on-screen keyboard with a visible, movable cursor;
- typed prompts and Quick prompts;
- editable Wi-Fi credentials stored in ESP32 NVS;
- editable LocalAI host, port and optional API key;
- separate model IDs for chat, speech-to-text and text-to-speech;
- optional TTS voice field, which may be left empty for backends that use a default voice;
- English, Polish and automatic reply-language modes;
- direct OpenAI-compatible LocalAI API calls;
- six-second microphone recording with STT retries and diagnostics;
- optional spoken replies returned as PCM WAV;
- browser installation, local PlatformIO builds and Cloudflare Pages publication;
- no IP addresses on Home or the boot screen; detailed addresses remain in Settings.

## Architecture

```text
CrowPanel S3                Elecrow AI Camera             Future CrowPanel P4
Touch / mic / speaker       Camera / mic / speaker       Separate firmware
        |                            |                              |
        +----------------------------+------------------------------+
                                     |
                         trusted LAN, HTTP API
                                     |
                         one LocalAI Docker service
                          http://SERVER_IP:8080
                                     |
          +--------------------------+--------------------------+
          |                          |                          |
  /v1/chat/completions      /v1/audio/transcriptions    /v1/audio/speech
       chat / vision                   STT                        TTS
```

The ESP32 does not run the AI model. It records input, sends API requests, renders answers and optionally plays returned WAV audio. Different device types can share the same LocalAI instance and select different model IDs.

A shared server simplifies installation, but it does not provide unlimited capacity. Chat, vision, STT and TTS compete for CPU, RAM and VRAM. Add a second LocalAI instance or host when simultaneous clients exceed the available resources.

## Quick LocalAI Docker setup

Docker is the primary backend path for this project. Download the official LocalAI Compose file and start it:

```bash
curl -fsSL https://localai.io/install/docker-compose.yaml -o docker-compose.yaml
docker compose up -d
```

Open the LocalAI interface on the server:

```text
http://localhost:8080
```

The official Compose setup uses persistent Docker volumes for models and runtime data. The default file starts with the CPU image. For NVIDIA, AMD, Intel or Vulkan acceleration, select the matching official LocalAI image and hardware block described in the LocalAI documentation.

### Example model IDs

Install models appropriate for your computer and copy their exact IDs into the panel settings.

| Capability | Example LocalAI model ID | Required by panel |
|---|---|---|
| Chat | `gemma-4-e2b-it-qat-q4_0` | Yes |
| Vision | `moondream2-20250414` | No, camera project only |
| Speech-to-text | `whisper-1` | Only for voice input |
| Text-to-speech | `pocket-tts` | Only for spoken replies |
| TTS voice | `alba` | Optional Pocket TTS example |

Check the IDs exposed by the server:

```bash
curl http://SERVER_IP:8080/v1/models
```

Chat works without STT or TTS. Voice input needs an STT model. Spoken replies need a TTS model.

### Configure the panel

1. Open **Settings > Wi-Fi**, enter the network and tap **Reconnect**.
2. Open **Settings > Server**.
3. Enter the LocalAI server private IP address or LAN hostname without `http://`.
4. Keep port `8080` unless the container is mapped to another port.
5. Enter an API key only when LocalAI authentication is enabled.
6. Open **Settings > Models** and enter the installed chat, STT and TTS model IDs.
7. Open **Settings > Voice** and choose the reply language, spoken replies and optional TTS voice.
8. Tap **Health** and test text, STT and TTS separately.

Do not use `localhost` or `127.0.0.1` on the panel. Those addresses refer to the ESP32 itself, not to the computer running LocalAI.

Full instructions are in [docs/LOCALAI_DOCKER_SETUP.md](docs/LOCALAI_DOCKER_SETUP.md).

### Optional setup scripts

The official Compose commands above are the primary instructions. The repository also contains optional helpers that download the same official Compose file, store it outside the repository, pull the referenced images and start the service. They do not build a custom Docker image and they do not install models automatically.

Windows PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File .\backend\start-localai.ps1
```

Linux or macOS:

```bash
./backend/start-localai.sh
```

Use `-Refresh` on Windows or `--refresh` on Linux/macOS to download a fresh copy of the official Compose file.

The official file starts the CPU image. For GPU acceleration, use the primary Compose instructions above and enable the matching image and device block before starting the service.

## English and Polish

The simplest voice example is English with `whisper-1`, `pocket-tts` and the `alba` voice. The panel also supports:

- Polish chat replies by selecting **Polish**;
- Polish speech recognition through an STT model that supports Polish;
- Polish spoken replies after installing a LocalAI TTS configuration that explicitly supports Polish;
- text-only Polish operation without any TTS model.

The TTS model and voice are configurable. Leave the TTS model empty to disable spoken replies, or leave the voice empty when the selected backend uses its own default.

See [docs/POLISH_SETUP.md](docs/POLISH_SETUP.md) for a detailed Polish setup and test order.

## Tested hardware profile

Use the normal build with the rear switches set to:

```text
S1 = 0
S0 = 0
Mode = MIC & SPK
PlatformIO environment = crowpanel_v12_local_ai
```

The working display baseline is preserved:

```text
Resolution:          800 x 480
Pixel clock:         16 MHz
Horizontal timing:   40 / 48 / 13
Vertical timing:     1 / 31 / 13
Microphone:          standard I2S
```

The PDM targets are diagnostic alternatives for compatible hardware revisions. Do not use them when the normal microphone works in the `0/0` switch position.

## Touch interface

### Home

Home shows camera-safe information:

- application version;
- Wi-Fi state;
- LocalAI state;
- optional STT and TTS readiness;
- readiness message.

It provides Type, Voice, Quick, Settings and spoken-reply controls.

### Settings

Settings uses four tabs:

- **Wi-Fi**: network name, masked password, reconnect action and panel network details;
- **Server**: LocalAI host, port, optional API key and service state;
- **Models**: chat, STT and TTS model IDs;
- **Voice**: reply language, spoken replies, optional TTS voice and microphone profile.

The bottom bar contains Health, About and Back.

### Text editing

Tap a text field to edit it. A vertical cursor marks the insertion point. Tap inside the text or use the left/right arrows to move it. Backspace removes the character before the cursor, new text is inserted at the cursor, and long input scrolls horizontally. Wi-Fi passwords and API keys stay masked unless Show is selected.

### Language

The selector offers:

```text
English | Polish | Auto
```

- **English** recognizes and answers in English.
- **Polish** recognizes and answers in Polish.
- **Auto** asks the chat model to answer in the language of the request.

## Build and upload locally with PlatformIO

Local compilation remains available:

```bash
pio run -e crowpanel_v12_local_ai
pio run -e crowpanel_v12_local_ai -t upload
pio device monitor -b 115200
```

Alternative S3 environments:

- `crowpanel_v12_local_ai_touch_0x14`;
- `crowpanel_v12_local_ai_mic_pdm`;
- `crowpanel_v12_local_ai_mic_pdm_touch_0x14`;
- backward-compatible `crowpanel_advance_7_esp32s3` aliases.

Copy `include/secrets.example.h` to `include/secrets.h` only when compile-time first-boot defaults are useful. The private file is ignored by Git and rejected by the public Cloudflare release build. All settings can instead be entered on the touchscreen.

See [docs/UPLOAD_WITH_CLION.md](docs/UPLOAD_WITH_CLION.md).

## Automatic website and firmware publication

Cloudflare Pages is the only automatic builder and publisher for the website and browser-installable firmware.

Use these Cloudflare Pages settings:

| Setting | Value |
|---|---|
| Build command | `bash scripts/build_pages.sh` |
| Build output directory | `web` |
| Root directory | Repository root, normally blank |

For every deployment, the script:

1. reads the release number from `VERSION`;
2. rejects private `secrets.h` files;
3. compiles `crowpanel_v12_local_ai`;
4. creates the factory image and app-only update image;
5. generates ESP Web Tools manifests, checksums and build metadata;
6. validates the target, partition layout, offsets and file integrity;
7. leaves the complete deployable website in `web/`.

A failed build exits with an error so Cloudflare does not publish an incomplete firmware release. Local PlatformIO compilation remains independent of this deployment path.

## API routes

The panel calls:

- `GET /v1/models`;
- `POST /v1/chat/completions`;
- `POST /v1/audio/transcriptions`;
- `POST /v1/audio/speech`.

Another local backend can be used when it implements compatible request and response formats.

## Network and privacy notes

- keep LocalAI on a trusted LAN or isolated VLAN;
- restrict TCP port `8080` with the host firewall;
- do not expose LocalAI directly to the Internet;
- use an API key when untrusted devices share the network;
- an API key controls access but does not encrypt plain HTTP traffic;
- do not commit `include/secrets.h`, `.env`, model files, build directories or runtime data.

See [docs/LOCAL_NETWORK_CHECKLIST.md](docs/LOCAL_NETWORK_CHECKLIST.md).

## Migrating from 0.5.x

A compatible app-only update preserves the old Wi-Fi, host, language and spoken-reply setting when **Erase device** is disabled. LocalAI-specific values use new defaults:

- port `8080`;
- chat model `gemma-4-e2b-it-qat-q4_0`;
- STT model `whisper-1`;
- TTS model `pocket-tts`;
- TTS voice `alba`.

The old Ollama model tag is not migrated because it does not guarantee a matching LocalAI model ID. Enter the LocalAI model IDs and run **Health** after updating.

## Project layout

```text
backend/                         optional LocalAI startup helpers
include/                         board configuration and release version
scripts/build_pages.sh            Cloudflare Pages build entrypoint
scripts/generate_version.py      shared firmware and website version generator
src/main.cpp                     CrowPanel S3 firmware
tools/                           firmware export and release verification
web/                             project website, photos and browser installer
docs/                            focused setup and troubleshooting guides
VERSION                          single release number
platformio.ini                   tested ESP32-S3 PlatformIO environments
CHANGELOG.md                     release history
THIRD_PARTY_NOTICES.md           dependency, service and media notices
```

The repository intentionally excludes private and generated local data such as:

```text
include/secrets.h
.pio/
.platformio/
.build-venv/
web/firmware/
.env
model files
```

## Documentation

- [Browser installation and downloads](docs/WEB_INSTALL.md)
- [LocalAI Docker setup](docs/LOCALAI_DOCKER_SETUP.md)
- [Detailed Polish setup](docs/POLISH_SETUP.md)
- [Upload with CLion and PlatformIO](docs/UPLOAD_WITH_CLION.md)
- [Local network checklist](docs/LOCAL_NETWORK_CHECKLIST.md)
- [Wi-Fi configuration](docs/WIFI_CONFIGURATION.md)
- [Hardware audio notes](docs/HARDWARE_AUDIO_NOTES.md)
- [Black-screen recovery](docs/TROUBLESHOOTING_BLACK_SCREEN.md)

## Other projects

- [CrowPanel Rotary Buddy](https://crowpanel-rotary-buddy.lepczynski.it/) - media control and animated desk buddy.
- [Online Admin Toolkit](https://admintoolkit.lepczynski.it/) - local-first browser utilities.
- [ESP32 Admin Pocket Toolkit](https://esp32-admin-toolkit.lepczynski.it/) - offline admin tools.
- [CrowPanel Pocket Arcade](https://pocket-arcade.lepczynski.it/) - touchscreen games.
- [ESP32 PC Control Deck](https://github.com/lepczynski-cloud/ESP32-PC-Control-Deck) - USB desktop controls.
- [ASCII Camera Studio](https://asciicamera.lepczynski.it/) - ASCII art in your browser.

More: [GitHub](https://github.com/lepczynski-cloud), [blog](https://lepczynski.it/), [YouTube](https://www.youtube.com/@WojciechLepczynski).

## Licensing

Firmware, website and helper scripts are released under the [MIT License](LICENSE). LocalAI, ESP Web Tools, libraries and downloaded models are separate projects with their own licenses. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
