# Validation report for the prepared 0.5.8 source package

- Nine offline release contract tests passed, including bad manifest offsets, chip mismatch, corrupted application image, unexpected NVS data and refusal to export with local secrets.
- Three Voice HTTP smoke tests passed with simulated speech inference and existing sandbox dependencies (FastAPI 0.128.2 / Starlette 0.50.0). This is not a test of the newly resolved dependency versions or native Windows speech modules.
- Shell syntax, Python compilation and JavaScript syntax checked.
- Desktop and mobile Chromium DOM/layout tests passed with embedded copies of the website's real assets and simulated release metadata. Valid metadata enables downloads; missing or inconsistent metadata disables them. Local HTTP navigation was blocked by the test environment; live CDN loading and Web Serial flashing were not tested.
- The complete Cloudflare build command was attempted, but the environment could not resolve the PyPI host to download PlatformIO. No firmware was compiled here. No synthetic firmware or manifest fixture is included in the repository. The actual firmware files will be produced by the configured Pages build only if compilation and all checks succeed.

Next validation on the target: run the first Cloudflare Pages build, inspect its generated release, flash an actual supported board, check Wi-Fi settings persistence after app-only update, and exercise Voice on Windows. Do not treat this report as a hardware validation or complete dependency security audit.

Repeat the firmware-contract tests with `python -m unittest discover -s tests -p 'test_*.py' -v`. Optional Voice smoke tests can be run with `python tests/voice_smoke.py` after installing the Voice dependencies plus `httpx` in a dedicated local test environment.
