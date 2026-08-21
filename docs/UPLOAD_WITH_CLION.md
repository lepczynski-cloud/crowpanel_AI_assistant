# Upload with CLion and PlatformIO

This repository is a PlatformIO project and can be opened directly in CLion.

## Required tools

- CLion
- PlatformIO plugin or PlatformIO Core
- Git installed and visible in `PATH`
- a USB driver for the ESP32-S3 serial port when required by Windows

## Open the project

1. Start CLion.
2. Select `File > Open`.
3. Choose the project folder or `platformio.ini`.
4. Let PlatformIO install the declared dependencies.

## First-boot defaults

Copy:

```text
include/secrets.example.h
```

to:

```text
include/secrets.h
```

Set initial values:

```cpp
#define WIFI_SSID "YOUR_WIFI_NAME"
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"
#define DEFAULT_AI_HOST "192.168.1.100"
#define DEFAULT_OLLAMA_MODEL "smollm2:latest"
```

`include/secrets.h` is ignored by Git. Starting with 0.5.0, the SSID and password are only first-boot defaults. Wi-Fi, server host, both ports, model, language, and TTS can all be changed from the Wi-Fi, Servers, and Assistant tabs and are stored in ESP32 NVS.

## Display-only test

Use this target only when validating a new board or diagnosing a black screen:

```bash
pio run -e crowpanel_v12_display_test -t upload
pio device monitor -b 115200
```

## Main assistant

The tested main target is:

```bash
pio run -e crowpanel_v12_local_ai -t upload
pio device monitor -b 115200
```

Do not run `erase` during a normal upgrade. This preserves the saved host, ports, model, TTS state, and any new on-device Wi-Fi settings.

## Alternate targets

```text
crowpanel_v12_local_ai_touch_0x14       alternate GT911 touch address
crowpanel_v12_local_ai_mic_pdm          alternate two-wire/PDM microphone
crowpanel_v12_local_ai_mic_pdm_touch_0x14
```

The normal `S1=0 / S0=0` MIC & SPK profile has been confirmed on the tested unit. Use an alternate target only for a specific hardware diagnosis.

## Clean a stale PlatformIO cache

When PlatformIO attempts to reuse an obsolete platform package, close CLion and run in PowerShell:

```powershell
Remove-Item -Recurse -Force "$env:USERPROFILE\.platformio\.cache"
Remove-Item -Recurse -Force "$env:USERPROFILE\.platformio\platforms\espressif32*"
```

Reopen the project and build:

```bash
pio run -e crowpanel_v12_local_ai
```
