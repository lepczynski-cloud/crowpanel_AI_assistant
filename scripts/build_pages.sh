#!/usr/bin/env bash
# Cloudflare Pages Git integration: compile and publish on every successful push.
set -Eeuo pipefail
cd "$(dirname "$0")/.."
export PLATFORMIO_SETTING_ENABLE_TELEMETRY=no
export PLATFORMIO_CORE_DIR="$PWD/.platformio"
if [[ -e include/secrets.h || -L include/secrets.h || -e include/arduino_secrets.h || -e arduino_secrets.h ]]; then
  echo 'Refusing public build: remove local secrets first.' >&2
  exit 1
fi
rm -rf web/firmware .pio/build/crowpanel_v12_local_ai
python3 -m venv .build-venv
source .build-venv/bin/activate
python -m pip install --disable-pip-version-check --no-input -r tools/requirements-build.txt
python -m unittest discover -s tests -p 'test_*.py' -v
if command -v node >/dev/null 2>&1; then node --check web/assets/site.js; fi
python -m platformio run -e crowpanel_v12_local_ai
python tools/export_web.py
python tools/verify_release.py
printf '\nVerified website and firmware. Deploy web/ only.\n'
