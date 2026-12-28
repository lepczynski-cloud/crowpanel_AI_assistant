# Browser installation and firmware publication

## Supported hardware

The public binary is compiled for the [CrowPanel Advance 7-inch ESP32-S3, 800 x 480](https://www.elecrow.com/crowpanel-advance-7-hmi-esp32-ai-display-800x480-ai-ips-touch-screen.html). The standard profile uses 16 MB flash, PSRAM, the default GT911 address and the V1.2-compatible standard I2S microphone path.

Do not flash the [1024 x 600 ESP32-P4 panel](https://www.elecrow.com/crowpanel-advanced-7inch-esp32-p4-hmi-ai-display-1024x600-ips-touch-screen-with-wifi-6-compatible-with-arduino-lvgl-micropython.html) with this image.

## Flash in a browser

1. Open the project website in desktop Chrome or Edge over HTTPS.
2. Connect the supported S3 panel with a USB data cable.
3. If required, hold BOOT, tap RESET and release BOOT.
4. Choose **Factory installation** for a new panel, recovery or a deliberate reset.
5. Choose **Update firmware** for an existing compatible installation.
6. Leave **Erase device** disabled during a normal update to preserve NVS settings.
7. Select the serial port and follow the ESP Web Tools dialog.
8. Press RESET after flashing if needed.
9. Run **Health** after the panel reconnects.

The ESP Web Tools module is loaded only after the user enables the browser installer. Direct binary downloads do not need the module.

## Factory installation

The factory manifest writes one merged image at `0x0`. It includes the bootloader, verified 16 MB partition table, OTA boot data and application. A factory installation resets saved Wi-Fi, LocalAI, model and language settings.

## Normal update

The update manifest writes only:

| Offset | File | Purpose |
|---:|---|---|
| `0x10000` | `local-desk-ai.update.bin` | application image |

It does not write the NVS partition from `0x9000` to `0xDFFF`, the bootloader, partition table or OTA boot data. This matches the established update method used by the project before the LocalAI migration.

Use the update image only when the panel already runs this project's compatible 16 MB partition layout and app0 boot slot. Leave **Erase device** disabled to keep saved settings. Use Factory installation for a new device, a changed partition layout or recovery from a damaged installation.

## Published artifacts

| File | Purpose |
|---|---|
| `local-desk-ai.factory.bin` | complete merged image written at `0x0` |
| `local-desk-ai.update.bin` | application image written at `0x10000` |
| `manifest.json` | factory installation manifest |
| `manifest-update.json` | app-only update manifest |
| `SHA256SUMS.txt` | SHA-256 integrity digests |
| `build-info.json` | version, target, revision, sizes and digests |

No Voice companion archive is published. Chat, STT and TTS are provided by the shared LocalAI backend.

## Automatic publication in Cloudflare Pages

The repository `VERSION` file is the single source of the release number. The panel and project website display only the release number, for example `0.6.5`. During a Cloudflare Pages build, the short source revision is retained in the unique installer build version, for example `0.6.5+gabcdef0`. Both installer manifests and `build-info.json` retain this identifier; `build-info.json` also exposes the plain `release_version` and separate `revision` fields.

Use these Cloudflare Pages settings:

| Setting | Value |
|---|---|
| Build command | `bash scripts/build_pages.sh` |
| Build output directory | `web` |
| Root directory | Repository root, normally blank |

The build script:

1. refuses a public build when a local secrets file is present;
2. generates the firmware version header;
3. compiles `crowpanel_v12_local_ai` with PlatformIO;
4. creates the factory and app-only update images;
5. validates the ESP32-S3 images and partition layout;
6. verifies that the update manifest writes only the app at `0x10000`;
7. generates and checks SHA-256 metadata;
8. leaves the complete deployable website in `web/`.

Cloudflare Pages is the only automatic builder and publisher for the website and browser-installable firmware.

## Manual flashing

### Complete factory image

```powershell
python -m pip install esptool==4.11.0
python -m esptool --chip esp32s3 --port COM3 write_flash 0x0 local-desk-ai.factory.bin
```

### App-only update

Do not run `erase_flash` when preserving NVS:

```powershell
python -m esptool --chip esp32s3 --port COM3 write_flash 0x10000 local-desk-ai.update.bin
```

Use the app-only command only with the compatible partition layout described above.

## Verify a digest

PowerShell:

```powershell
Get-FileHash .\local-desk-ai.factory.bin -Algorithm SHA256
```

Linux or macOS:

```bash
sha256sum local-desk-ai.factory.bin
```

Checksums verify integrity, not an author signature.

## Build locally instead

```bash
pio run -e crowpanel_v12_local_ai
pio run -e crowpanel_v12_local_ai -t upload
```

For black-screen recovery, see [TROUBLESHOOTING_BLACK_SCREEN.md](TROUBLESHOOTING_BLACK_SCREEN.md). For alternate S3 touch or microphone targets, see [UPLOAD_WITH_CLION.md](UPLOAD_WITH_CLION.md).
