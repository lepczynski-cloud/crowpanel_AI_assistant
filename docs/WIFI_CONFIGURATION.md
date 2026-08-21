# Touchscreen Wi-Fi configuration

Version 0.5.7 stores the Wi-Fi network name and password in the same ESP32 NVS namespace as the local AI settings.

## First boot

`include/secrets.h` supplies first-boot defaults. When no NVS Wi-Fi values exist, firmware copies a real SSID and password into the `assistant` NVS namespace once. The placeholder SSID and password are deliberately not stored. Later uploads keep saved credentials unless NVS is deliberately erased or the values are changed on screen.

## Change network without rebuilding

1. Open **Settings**.
2. Select the **Wi-Fi** tab.
3. Edit **Wi-Fi name**.
4. Edit **Wi-Fi password**. The value is masked; use **Show** only when needed.
5. Tap **Reconnect**.
6. Run **Health** after the panel connects.

The on-screen keyboard supports uppercase letters, numbers, common symbols, spaces, Backspace, Clear, and password Show/Hide.

## Privacy

The SSID is shown only in Settings and Serial diagnostics. The password is masked on screen. Both values are stored locally in ESP32 NVS. The project does not upload them anywhere.

ESP32 NVS storage is local persistence, not a replacement for full flash encryption. Anyone with physical access and suitable tools may be able to recover unencrypted flash contents. Do not publish `include/secrets.h`; enable ESP32 flash encryption separately when that threat model matters.

## Reset

A full PlatformIO erase removes NVS settings:

```bash
pio run -e crowpanel_v12_local_ai -t erase
```

After the next upload, the firmware uses the first-boot defaults from `include/secrets.h` again.
