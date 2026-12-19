# Browser installation and downloads

## Supported hardware

The public binary is compiled from `crowpanel_v12_local_ai`, the same profile used in the existing project. It is intended for the CrowPanel Advance 7-inch ESP32-S3 v1.2 with 800 x 480 RGB, 16 MB flash, PSRAM, the default GT911 address and standard I2S microphone. Set the rear switches to S1=0, S0=0 (MIC & SPK). The website cannot distinguish all ESP32-S3 display boards: do not flash another device simply because the chip matches.

## Flash in your browser

1. Open the project website using desktop Chrome or Edge over HTTPS.
2. Connect the correct board with a USB data cable. If necessary, enter download mode by holding BOOT, briefly pressing RESET and releasing BOOT.
3. Choose **Factory installation** for a new board or recovery. It overwrites the NVS settings area even without the full erase option. Back up or write down your Wi-Fi and server settings before proceeding.
4. Choose **Update firmware** only if the existing device uses the original project's `default_16MB.csv` layout and boots `app0` at `0x10000`. Do not select **Erase device** when updating. An erased board requires a factory installation. If you have used a different layout or OTA slot, use factory installation instead.
5. Click Enable browser installer, then the installation button. Select the serial port, review the erase option and follow the ESP Web Tools dialog. Press RESET after flashing if needed.
6. Configure Wi-Fi, local server host, model and language using the panel's touchscreen Settings. No private credentials are built into the public firmware.

The installer module (ESP Web Tools 10.4.0) is loaded from unpkg only when requested. Direct downloads do not need the installer module. The installation website must be served over HTTPS (localhost also works for development).

## Download and flash manually

The website provides these artifacts from the same successful deployment:

| File | Offset / purpose |
| --- | --- |
| `local-desk-ai.factory.bin` | `0x0`, full merged image; overwrites settings |
| `local-desk-ai.update.bin` | `0x10000`, application only; same partition layout and app0 required |
| `local-desk-ai-voice-windows.zip` | Optional Voice companion source and Windows launcher |
| `SHA256SUMS.txt` | Verify each download |
| `build-info.json` | Release version, build commit suffix, target, file sizes and digests |

For developers using esptool 4.x (replace COM3 with your actual serial port; Linux/macOS users can use the appropriate `/dev/...` device):

```powershell
python -m pip install esptool==4.11.0
python -m esptool --chip esp32s3 --port COM3 write_flash 0x0 local-desk-ai.factory.bin
```

For an existing, compatible app0 installation (no erase):

```powershell
python -m esptool --chip esp32s3 --port COM3 write_flash 0x10000 local-desk-ai.update.bin
```

Verify the SHA-256 digest before flashing, for example:

```powershell
Get-FileHash .\local-desk-ai.factory.bin -Algorithm SHA256
```

Compare with the published `SHA256SUMS.txt`. Checksums verify integrity, not a cryptographic signature from the author.

## After installation

Install Ollama on your computer, download a compatible model, and make Ollama reachable from the panel on a trusted LAN. For text and quick prompts you do not need any other software. Follow [local network setup](LOCAL_NETWORK_CHECKLIST.md).

For optional voice, extract the downloadable Windows companion ZIP, install Python 3.10-3.13 (3.12 recommended) if needed and double-click `START_VOICE_SERVER.cmd`. The launcher installs dependencies and models in a private environment on first use. The project is local-first, not a standalone LLM running on the panel.

If the screen remains black, see [black-screen recovery](TROUBLESHOOTING_BLACK_SCREEN.md). For alternate touch/PDM targets, [build locally with PlatformIO](UPLOAD_WITH_CLION.md).
