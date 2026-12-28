# Third-party notices

This repository does not include third-party model files, Docker images, Python wheels or PlatformIO packages. They are downloaded from their upstream sources when the user builds the firmware or starts LocalAI. Every component remains subject to its upstream license.

## Firmware dependencies

- **LovyanGFX**: FreeBSD-style license.
- **ArduinoJson**: MIT License.
- **Arduino-ESP32 and the PlatformIO Espressif32 platform**: upstream component licenses apply.

Exact dependency versions are declared in `platformio.ini`.

## Backend and models

- **LocalAI** is an independent project. The optional helper scripts download its official Docker Compose file and use upstream container images.
- Chat, vision, speech-to-text and text-to-speech models are not redistributed by this repository. Their individual model and backend licenses apply.
- Docker and hardware acceleration runtimes remain separate software supplied by their respective vendors.

## Website and build tools

- **ESP Web Tools 10.4.0** is loaded from unpkg only after the user enables browser flashing; its upstream license applies.
- **PlatformIO Core and esptool** are installed only in the build environment and are pinned in `tools/requirements-build.txt`; their upstream licenses apply.
- Device photographs and related-project previews in `web/assets/` are supplied by the project author.

No third-party license is replaced or modified by this notice.
