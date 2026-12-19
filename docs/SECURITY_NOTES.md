# Security and privacy notes for 0.5.8

## Changes

The prior requirements permitted vulnerable versions in older virtual environments. This release raises the minimum versions for FastAPI (0.145), Starlette (1.3.1), Requests (2.33.0) and urllib3 (2.8.1); the Voice launcher fingerprint changes so existing private environments are refreshed on the next launch. Newer compatible versions may be resolved. The changes address known upstream advisories, not necessarily reachable vulnerabilities in this application's exact API usage.

- [Requests CVE-2024-47081](https://github.com/advisories/GHSA-9hjg-9r4m-mvj7), patched in 2.32.4.
- [Requests CVE-2026-25645](https://github.com/advisories/GHSA-gc5v-m9x4-r6x2), patched in 2.33.0; affects a utility the project does not call directly.
- [Starlette CVE-2026-48710](https://github.com/advisories/GHSA-86qp-5c8j-p5mr), [CVE-2026-48818](https://github.com/advisories/GHSA-wqp7-x3pw-xc5r) and [CVE-2026-54283](https://github.com/advisories/GHSA-82w8-qh3p-5jfq), addressed by Starlette 1.3.1 or later.
- [urllib3 security release 2.8.1](https://github.com/urllib3/urllib3/blob/main/CHANGES.rst), December 15, 2026.
- [ArduinoJson parser security update](https://arduinojson.org/news/2026/03/02/security-update/): the existing pinned version 6.21.6 already includes the March 2026 fix. Keep it rather than migrating to the incompatible major version solely for that fix.

The renderer, board pinout, Arduino core, LovyanGFX and other hardware-dependent code are retained from 0.5.7 to avoid untested regressions. The firmware platform currently supplies Arduino-ESP32 2.0.17 / ESP-IDF 4.4.7; the platform pin is not evidence that every ESP-IDF vulnerability is fixed. Migrating to an Arduino 3.x/ESP-IDF 5.x toolchain is a separate hardware-validation task. The known working PCM-only faster-whisper 1.2.1 / Piper 1.7.0 path is preserved.

## Application hardening

- Voice request bodies are bounded (1 MiB for STT/proxy, 16 KiB for TTS) including streamed bodies.
- WAV inputs must have supported channels, sample rate, duration and complete data before resampling or debug recording. The panel's standard six-second 16 kHz mono format remains supported.
- Diagnostic audio capture is off by default. STT logs report transcript length, not the transcript. Existing diagnostic files are not automatically deleted; delete `server/debug/last_stt.wav` manually if no longer needed. Re-enable `SaveLastWav` only for troubleshooting.
- Public firmware builds reject local secrets; the factory image verifier checks blank NVS, and the Voice archive uses an explicit allowlist.

## Local network boundaries

Neither this firmware nor the Voice service supplies authenticated/encrypted local API transport. Wi-Fi settings are stored in NVS and are not protected by a project-level flash-encryption scheme. Do not expose Ollama (11434) or Voice (8080) to the public Internet. Use a trusted or isolated LAN, firewall rules restricted to the panel's IP or trusted subnet, and never configure router port forwarding for these ports. Stop the optional Voice process when it is not needed. If you need authentication or encrypted communication across networks, add a separate tested design rather than forwarding these ports.

The project website does not load external fonts, analytics or remote project images. Its pinned ESP Web Tools module is loaded from unpkg only when the user requests browser installation. Direct binary downloads work independently of the CDN. SHA-256 verification is an integrity check rather than secure boot or firmware signing.

This is a targeted review of known advisories and source paths, not a complete dependency audit. Test the refreshed Windows environment, local STT/TTS and physical board before rolling out the new version. Review resolved dependencies periodically with an appropriate scanner; faster-whisper's intentional missing PyAV dependency must be interpreted in the context of this project's PCM-only compatibility layer.
